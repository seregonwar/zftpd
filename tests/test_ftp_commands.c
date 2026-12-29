#include "ftp_commands.h"
#include "ftp_crypto.h"
#include "ftp_session.h"
#include <arpa/inet.h>
#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define CHECK(x) do { \
  if (!(x)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
    return -1; \
  } \
} while (0)

static int make_tcp_pair(int *server_fd, int *client_fd,
                         struct sockaddr_in *client_addr) {
  int listener = socket(AF_INET, SOCK_STREAM, 0);
  if (listener < 0) return -1;
  int one = 1;
  (void)setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  addr.sin_port = 0;
  if (bind(listener, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
      listen(listener, 1) != 0) {
    close(listener);
    return -1;
  }

  socklen_t len = (socklen_t)sizeof(addr);
  if (getsockname(listener, (struct sockaddr *)&addr, &len) != 0) {
    close(listener);
    return -1;
  }

  int client = socket(AF_INET, SOCK_STREAM, 0);
  if (client < 0 || connect(client, (struct sockaddr *)&addr, len) != 0) {
    if (client >= 0) close(client);
    close(listener);
    return -1;
  }
  struct sockaddr_in peer;
  socklen_t peer_len = (socklen_t)sizeof(peer);
  int server = accept(listener, (struct sockaddr *)&peer, &peer_len);
  close(listener);
  if (server < 0) {
    close(client);
    return -1;
  }

  *server_fd = server;
  *client_fd = client;
  if (client_addr != NULL) *client_addr = peer;
  return 0;
}

static int read_reply_code(int fd) {
  char buf[1024];
  ssize_t n = recv(fd, buf, sizeof(buf) - 1U, 0);
  if (n < 3) return -1;
  buf[n] = '\0';
  if (buf[0] < '0' || buf[0] > '9' ||
      buf[1] < '0' || buf[1] > '9' ||
      buf[2] < '0' || buf[2] > '9') return -1;
  return ((buf[0] - '0') * 100) + ((buf[1] - '0') * 10) +
         (buf[2] - '0');
}
static int expect_reply(int peer_fd, ftp_error_t result, int code) {
  CHECK(result == FTP_OK);
  CHECK(read_reply_code(peer_fd) == code);
  return 0;
}

static int read_reply_line(int fd, char *buf, size_t size) {
  struct timespec now;
  if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return -1;
  const int64_t deadline = (int64_t)now.tv_sec * 1000 +
                           now.tv_nsec / 1000000 + 1000;
  size_t used = 0U;
  while ((used + 1U) < size) {
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return -1;
    int64_t remaining = deadline - ((int64_t)now.tv_sec * 1000 +
                                    now.tv_nsec / 1000000);
    if (remaining <= 0) return -1;
    struct pollfd pfd = {.fd = fd, .events = POLLIN};
    int ready = poll(&pfd, 1, (int)remaining);
    if (ready < 0 && errno == EINTR) continue;
    if (ready <= 0) return -1;
    ssize_t n = recv(fd, buf + used, 1U, 0);
    if (n < 0 && errno == EINTR) continue;
    if (n != 1) return -1;
    used++;
    if (used >= 2U && buf[used - 2U] == '\r' && buf[used - 1U] == '\n') {
      buf[used] = '\0';
      return 0;
    }
  }
  return -1;
}

static int test_feat_reply(ftp_session_t *session, int peer_fd) {
  CHECK(cmd_FEAT(session, NULL) == FTP_OK);
  char line[1024];
  CHECK(read_reply_line(peer_fd, line, sizeof(line)) == 0);
  CHECK(strncmp(line, "211-", 4U) == 0);
  size_t features = 0U;
  size_t raw_only = 0U;
  while (features < 64U) {
    CHECK(read_reply_line(peer_fd, line, sizeof(line)) == 0);
    if (strcmp(line, "211 End\r\n") == 0) {
      CHECK(features > 0U);
#if defined(PLATFORM_PS4) || defined(PLATFORM_PS5)
      CHECK(raw_only == 1U);
#else
      CHECK(raw_only == 0U);
#endif
      return 0;
    }
    /* RFC 2389: exactly one space before each feature label. */
    CHECK(line[0] == ' ' && line[1] > ' ');
    if (strcmp(line, " XZFTPD-RETR RAW-ONLY\r\n") == 0) raw_only++;
    features++;
  }
  return -1;
}

static int test_multiline_numeric_lines(ftp_session_t *session, int peer_fd) {
  const char *lines[] = {"Help", "214 More help", "123 Other number",
                         "12", "2", "", " Existing indent", "Plain text", "End"};
  const char *expected[] = {"214-Help\r\n", " 214 More help\r\n",
                            " 123 Other number\r\n", "12\r\n", "2\r\n", "\r\n",
                            " Existing indent\r\n", "Plain text\r\n", "214 End\r\n"};
  CHECK(ftp_session_send_multiline_reply(session, FTP_REPLY_214_HELP, lines,
                                        sizeof(lines) / sizeof(lines[0])) == FTP_OK);
  for (size_t i = 0U; i < sizeof(expected) / sizeof(expected[0]); i++) {
    char line[1024];
    CHECK(read_reply_line(peer_fd, line, sizeof(line)) == 0);
    CHECK(strcmp(line, expected[i]) == 0);
  }
  return 0;
}

static int create_file(const char *path, const char *contents) {
  FILE *fp = fopen(path, "wb");
  if (fp == NULL) return -1;
  size_t len = strlen(contents);
  int ok = fwrite(contents, 1U, len, fp) == len;
  if (fclose(fp) != 0) ok = 0;
  return ok ? 0 : -1;
}

static int test_control_and_files(ftp_session_t *session, int peer_fd,
                                  const char *root) {
  CHECK(expect_reply(peer_fd, cmd_USER(session, "tester"), 230) == 0);
  CHECK(session->authenticated == 1U);
  CHECK(expect_reply(peer_fd, cmd_PASS(session, "ignored"), 230) == 0);
  CHECK(expect_reply(peer_fd, cmd_PWD(session, NULL), 257) == 0);

  CHECK(expect_reply(peer_fd, cmd_MKD(session, "work"), 257) == 0);
  char work[FTP_PATH_MAX];
  CHECK(snprintf(work, sizeof(work), "%s/work", root) > 0);
  struct stat st;
  CHECK(stat(work, &st) == 0 && S_ISDIR(st.st_mode));
  CHECK(expect_reply(peer_fd, cmd_SIZE(session, "work"), 550) == 0);
  CHECK(expect_reply(peer_fd, cmd_SIZE(session, "missing.txt"), 550) == 0);
  char fifo[FTP_PATH_MAX];
  CHECK(snprintf(fifo, sizeof(fifo), "%s/fifo", root) > 0);
  CHECK(mkfifo(fifo, 0600) == 0);
  CHECK(expect_reply(peer_fd, cmd_SIZE(session, "fifo"), 550) == 0);
  CHECK(unlink(fifo) == 0);
  CHECK(expect_reply(peer_fd, cmd_CWD(session, "work"), 250) == 0);
  CHECK(expect_reply(peer_fd, cmd_CDUP(session, NULL), 250) == 0);

  char old_path[FTP_PATH_MAX];
  char new_path[FTP_PATH_MAX];
  CHECK(snprintf(old_path, sizeof(old_path), "%s/old.txt", root) > 0);
  CHECK(snprintf(new_path, sizeof(new_path), "%s/new.txt", root) > 0);
  CHECK(create_file(old_path, "hello") == 0);

  CHECK(expect_reply(peer_fd, cmd_RNFR(session, "old.txt"), 350) == 0);
  CHECK(expect_reply(peer_fd, cmd_RNTO(session, "new.txt"), 250) == 0);
  CHECK(access(old_path, F_OK) != 0);
  CHECK(access(new_path, F_OK) == 0);

  CHECK(expect_reply(peer_fd, cmd_SIZE(session, "new.txt"), 213) == 0);
  CHECK(expect_reply(peer_fd, cmd_MDTM(session, "new.txt"), 213) == 0);
  CHECK(expect_reply(peer_fd, cmd_SITE(session, "CHMOD 0644 new.txt"), 200) == 0);

  CHECK(expect_reply(peer_fd, cmd_DELE(session, "new.txt"), 250) == 0);
  CHECK(access(new_path, F_OK) != 0);
  CHECK(expect_reply(peer_fd, cmd_RMD(session, "work"), 250) == 0);
  CHECK(access(work, F_OK) != 0);
  return 0;
}
static int test_parameters_and_extensions(ftp_session_t *session, int peer_fd) {
  CHECK(expect_reply(peer_fd, cmd_REST(session, "123"), 350) == 0);
  CHECK(session->restart_offset == (off_t)123);
  CHECK(expect_reply(peer_fd, cmd_REST(session, "-1"), 501) == 0);

  CHECK(expect_reply(peer_fd, cmd_TYPE(session, "A"), 200) == 0);
  CHECK(session->transfer_type == FTP_TYPE_ASCII);
  CHECK(expect_reply(peer_fd, cmd_TYPE(session, "I"), 200) == 0);
  CHECK(session->transfer_type == FTP_TYPE_BINARY);
  CHECK(expect_reply(peer_fd, cmd_TYPE(session, "Z"), 504) == 0);

  CHECK(expect_reply(peer_fd, cmd_MODE(session, "S"), 200) == 0);
  CHECK(session->transfer_mode == FTP_MODE_STREAM);
  CHECK(expect_reply(peer_fd, cmd_MODE(session, "B"), 504) == 0);
  CHECK(expect_reply(peer_fd, cmd_STRU(session, "F"), 200) == 0);
  CHECK(session->file_structure == FTP_STRU_FILE);

  CHECK(expect_reply(peer_fd, cmd_OPTS(session, "UTF8 ON"), 200) == 0);
  CHECK(expect_reply(peer_fd, cmd_OPTS(session, "MLST type;size;"), 200) == 0);
  CHECK(expect_reply(peer_fd, cmd_CLNT(session, "zftpd-test"), 200) == 0);
  CHECK(expect_reply(peer_fd, cmd_SYST(session, NULL), 215) == 0);
  CHECK(expect_reply(peer_fd, cmd_STAT(session, NULL), 211) == 0);
  return 0;
}
static int test_data_channels(ftp_session_t *session, int peer_fd) {
  CHECK(expect_reply(peer_fd, cmd_PASV(session, NULL), 227) == 0);
  CHECK(session->pasv_fd >= 0);
  CHECK(session->data_mode == FTP_DATA_MODE_PASSIVE);

  CHECK(expect_reply(peer_fd, cmd_EPSV(session, NULL), 229) == 0);
  CHECK(session->pasv_fd >= 0);
  CHECK(session->data_mode == FTP_DATA_MODE_PASSIVE);

  CHECK(expect_reply(peer_fd, cmd_PORT(session, "127,0,0,1,8,1"), 200) == 0);
  CHECK(session->data_mode == FTP_DATA_MODE_ACTIVE);
  CHECK(expect_reply(peer_fd, cmd_PORT(session, "300,0,0,1,8,1"), 501) == 0);
  CHECK(expect_reply(peer_fd, cmd_PORT(session, "127,0,0,1,8,1junk"), 501) == 0);
#if FTP_ENABLE_CRYPTO
  CHECK(expect_reply(peer_fd, cmd_AUTH(session, "TLS"), 504) == 0);
#endif
  return 0;
}

static int test_copy_validation(ftp_session_t *session, int peer_fd,
                                const char *root) {
  char path[FTP_PATH_MAX];
  CHECK(snprintf(path, sizeof(path), "%s/copy.txt", root) > 0);
  CHECK(create_file(path, "copy") == 0);
  CHECK(expect_reply(peer_fd, cmd_CPFR(session, "copy.txt"), 350) == 0);
  CHECK(expect_reply(peer_fd, cmd_CPTO(session, "copy.txt"), 553) == 0);
  CHECK(session->copy_in_progress == 0);
  CHECK(unlink(path) == 0);
  return 0;
}
/* Reads one whole reply line, CRLF included, so a 227 can be parsed. */
static int read_full_line(int fd, char *buf, size_t size) {
  size_t used = 0U;
  while (used + 1U < size) {
    char c;
    ssize_t n = recv(fd, &c, 1U, 0);
    if (n < 0 && errno == EINTR) continue;
    if (n != 1) return -1;
    buf[used++] = c;
    if (c == '\n') {
      buf[used] = '\0';
      return 0;
    }
  }
  return -1;
}

#if FTP_ENABLE_CRYPTO
/* An encrypted data channel cannot use sendfile, and must not answer 426. */
static int test_retr_buffered_encrypted(ftp_session_t *session, int peer_fd,
                                        const char *root) {
  static const char payload[] = "encrypted-retr-payload";
  char path[FTP_PATH_MAX];
  CHECK(snprintf(path, sizeof(path), "%s/retr.bin", root) > 0);
  CHECK(create_file(path, payload) == 0);

  CHECK(cmd_PASV(session, NULL) == FTP_OK);
  char reply[256];
  CHECK(read_full_line(peer_fd, reply, sizeof(reply)) == 0);
  CHECK(strncmp(reply, "227", 3U) == 0);
  const char *open = strchr(reply, '(');
  CHECK(open != NULL);
  unsigned a = 0, b = 0, c = 0, d = 0, p1 = 0, p2 = 0;
  CHECK(sscanf(open + 1, "%u,%u,%u,%u,%u,%u", &a, &b, &c, &d, &p1, &p2) == 6);
  CHECK(a == 127 && b == 0 && c == 0 && d == 1);

  /* A previous test left REST 123 behind; start this transfer from zero. */
  CHECK(cmd_REST(session, "0") == FTP_OK);
  CHECK(read_full_line(peer_fd, reply, sizeof(reply)) == 0);
  CHECK(strncmp(reply, "350", 3U) == 0);

  int data_fd = socket(AF_INET, SOCK_STREAM, 0);
  CHECK(data_fd >= 0);
  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  addr.sin_port = htons((uint16_t)((p1 << 8) | p2));
  CHECK(connect(data_fd, (struct sockaddr *)&addr, sizeof(addr)) == 0);

  uint8_t key[32];
  uint8_t nonce[12];
  memset(key, 0x5a, sizeof(key));
  memset(nonce, 0, sizeof(nonce));
  ftp_crypto_init(&session->crypto, key, nonce);
  session->crypto.active = 1;

  CHECK(cmd_RETR(session, "retr.bin") == FTP_OK);
  session->crypto.active = 0;

  char retr_reply[512];
  CHECK(read_full_line(peer_fd, retr_reply, sizeof(retr_reply)) == 0);
  CHECK(strncmp(retr_reply, "150", 3U) == 0);
  char received[sizeof(payload)];
  size_t used = 0U;
  while (used < sizeof(payload) - 1U) {
    ssize_t n = recv(data_fd, received + used, sizeof(payload) - 1U - used, 0);
    if (n <= 0) break;
    used += (size_t)n;
  }
  CHECK(read_full_line(peer_fd, retr_reply, sizeof(retr_reply)) == 0);
  CHECK(strncmp(retr_reply, "226", 3U) == 0);
  CHECK(used == sizeof(payload) - 1U);

  ftp_crypto_ctx_t client;
  ftp_crypto_init(&client, key, nonce);
  ftp_crypto_xor(&client, received, used);
  CHECK(memcmp(received, payload, used) == 0);

  close(data_fd);
  CHECK(unlink(path) == 0);
  return 0;
}
#endif

/* Stands in for a busy machine: new threads start late while the flag is set. */
typedef struct {
  void *(*routine)(void *);
  void *arg;
} late_thread_t;

static int g_late_threads = 0;

static void *late_thread(void *opaque) {
  late_thread_t start = *(late_thread_t *)opaque;
  free(opaque);
  usleep(200000);
  return start.routine(start.arg);
}

int pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                   void *(*routine)(void *), void *arg) {
  int (*real)(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
  void *symbol = dlsym(RTLD_NEXT, "pthread_create");
  memcpy(&real, &symbol, sizeof(real));
  if (g_late_threads == 0) return real(thread, attr, routine, arg);
  late_thread_t *start = malloc(sizeof(*start));
  if (start == NULL) return ENOMEM;
  start->routine = routine;
  start->arg = arg;
  return real(thread, attr, late_thread, start);
}

/* Both receive buffers fill before the writer runs: it used to deadlock. */
static int test_stor_late_writer(ftp_session_t *session, int peer_fd,
                                 const char *root) {
  enum { WORDS = 1024 * 1024 };
  uint32_t *data = malloc(WORDS * sizeof(*data));
  CHECK(data != NULL);
  for (uint32_t i = 0U; i < WORDS; i++) data[i] = i;

  CHECK(expect_reply(peer_fd, cmd_PASV(session, NULL), 227) == 0);
  struct sockaddr_in addr;
  socklen_t len = (socklen_t)sizeof(addr);
  CHECK(getsockname(session->pasv_fd, (struct sockaddr *)&addr, &len) == 0);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

  pid_t sender = fork();
  CHECK(sender >= 0);
  if (sender == 0) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    const char *p = (const char *)data;
    size_t left = WORDS * sizeof(*data);
    if (fd < 0 || connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) _exit(1);
    while (left > 0U) {
      ssize_t n = send(fd, p, left, 0);
      if (n <= 0) _exit(1);
      p += n;
      left -= (size_t)n;
    }
    _exit(0);
  }

  alarm(20U); /* a deadlock must fail the test, not hang it */
  g_late_threads = 1;
  CHECK(cmd_STOR(session, "late.bin") == FTP_OK);
  g_late_threads = 0;
  alarm(0U);
  int status = -1;
  CHECK(waitpid(sender, &status, 0) == sender && status == 0);
  char reply[256];
  CHECK(read_full_line(peer_fd, reply, sizeof(reply)) == 0);
  CHECK(strncmp(reply, "150", 3U) == 0);
  CHECK(read_full_line(peer_fd, reply, sizeof(reply)) == 0);
  CHECK(strncmp(reply, "226", 3U) == 0);

  char path[FTP_PATH_MAX];
  CHECK(snprintf(path, sizeof(path), "%s/late.bin", root) > 0);
  FILE *file = fopen(path, "rb");
  CHECK(file != NULL);
  uint32_t *stored = malloc(WORDS * sizeof(*stored));
  CHECK(stored != NULL);
  CHECK(fread(stored, sizeof(*stored), WORDS, file) == WORDS);
  CHECK(fgetc(file) == EOF);
  CHECK(memcmp(stored, data, WORDS * sizeof(*data)) == 0);
  (void)fclose(file);
  free(stored);
  free(data);
  CHECK(unlink(path) == 0);
  return 0;
}

static int test_port_arguments(ftp_session_t *session, int peer_fd) {
  static const char *const bad[] = {
      "", "127,0,0,1,4", "127,0,0,1,4,", "127,0,0,1,4,1,2", "127,0,0,1,4,1x",
      "127.0.0.1,4,1", "127,0,0,1,256,1", "127,0,0,1,-1,1", "127,,0,1,4,1",
      "127,0,0,1,99999999999999999999,1", "10,0,0,1,4,1"};
  for (size_t i = 0U; i < sizeof(bad) / sizeof(bad[0]); i++) {
    CHECK(expect_reply(peer_fd, cmd_PORT(session, bad[i]), 501) == 0);
  }
  CHECK(expect_reply(peer_fd, cmd_PORT(session, "127,0,0,1,4,210"), 200) == 0);
  CHECK(ntohs(session->data_addr.sin_port) == 1234U);
  CHECK(session->data_addr.sin_addr.s_addr == htonl(INADDR_LOOPBACK));
  CHECK(expect_reply(peer_fd, cmd_PORT(session, " 127, 0,0,1,4,1 "), 200) == 0);
  return 0;
}

int main(void) {
  char root[] = "/tmp/zftpd-ftp-commands-XXXXXX";
  CHECK(mkdtemp(root) != NULL);

  int server_fd = -1;
  int peer_fd = -1;
  struct sockaddr_in client_addr;
  memset(&client_addr, 0, sizeof(client_addr));
  CHECK(make_tcp_pair(&server_fd, &peer_fd, &client_addr) == 0);

  ftp_session_t session;
  CHECK(ftp_session_init(&session, server_fd, &client_addr, 99U, root) == FTP_OK);

  CHECK(test_feat_reply(&session, peer_fd) == 0);
  CHECK(test_multiline_numeric_lines(&session, peer_fd) == 0);
  CHECK(test_control_and_files(&session, peer_fd, root) == 0);
  CHECK(test_parameters_and_extensions(&session, peer_fd) == 0);
  CHECK(test_port_arguments(&session, peer_fd) == 0);
  CHECK(test_data_channels(&session, peer_fd) == 0);
  CHECK(test_copy_validation(&session, peer_fd, root) == 0);
#if FTP_ENABLE_CRYPTO
  CHECK(test_retr_buffered_encrypted(&session, peer_fd, root) == 0);
#endif
  CHECK(test_stor_late_writer(&session, peer_fd, root) == 0);

  ftp_session_cleanup(&session);
  close(peer_fd);
  CHECK(rmdir(root) == 0);
  puts("test_ftp_commands: ok");
  return 0;
}
