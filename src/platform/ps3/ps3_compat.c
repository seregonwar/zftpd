/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

/**
 * @file ps3_compat.c
 * @brief POSIX threads, clocks and file calls on top of PS3 lv2 syscalls
 *
 * newlib declares the pthread types as 32-bit ids and implements none of the
 * functions.  lv2 object ids fit in them, so each POSIX object simply holds the
 * id of its lv2 counterpart, created on first use when it was initialised
 * statically.
 */

#include "ps3_compat.h"
#include "ps3_background.h"

#include <ppu-lv2.h> /* first: <sys/cond.h> uses its macros */

#include <lv2/sysfs.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/reent.h>
#include <sys/cond.h>
#include <sys/mutex.h>
#include <sys/socket.h>
#include <sys/statvfs.h>
#include <sys/systime.h>
#include <sys/thread.h>
#include <sysmodule/sysmodule.h>

#define ID_NONE 0xFFFFFFFFU /* PTHREAD_MUTEX_INITIALIZER */
#define THREAD_PRIORITY 1500
#ifdef PS3_PLUGIN
/* A copy needs 2.4 KB per folder level: PAL_MOVE_MAX_DEPTH (see the Makefile)
 * keeps it inside. */
#define THREAD_STACK_DEFAULT (64U * 1024U)
#else
#define THREAD_STACK_DEFAULT (512U * 1024U)
#endif

#define LV2_EAGAIN ((s32)0x80010001)
#define LV2_ENOMEM ((s32)0x80010004)
#define LV2_EBUSY ((s32)0x8001000A)
#define LV2_ETIMEDOUT ((s32)0x8001000B)

static int lv2_to_errno(s32 rc) {
  switch (rc) {
  case 0: return 0;
  case LV2_EAGAIN: return EAGAIN;
  case LV2_ENOMEM: return ENOMEM;
  case LV2_EBUSY: return EBUSY;
  case LV2_ETIMEDOUT: return ETIMEDOUT;
  default: return EINVAL;
  }
}

/* Microseconds left until an absolute CLOCK_REALTIME deadline.  Never 0, which
 * lv2 reads as "wait forever". */
static u64 usec_until(const struct timespec *deadline) {
  struct timespec now = {0};
  (void)clock_gettime(CLOCK_REALTIME, &now);
  int64_t left = ((int64_t)deadline->tv_sec - (int64_t)now.tv_sec) * 1000000 +
                 ((int64_t)deadline->tv_nsec - (int64_t)now.tv_nsec) / 1000;
  return (left > 0) ? (u64)left : 1U;
}

/*===========================================================================*
 * MUTEX
 *===========================================================================*/

static int mutex_create(pthread_mutex_t *mutex, int recursive) {
  sys_mutex_attr_t attr;
  sys_mutex_t id = 0;
  memset(&attr, 0, sizeof(attr));
  sysMutexAttrInitialize(attr);
  if (recursive != 0) attr.attr_recursive = SYS_MUTEX_ATTR_RECURSIVE;
  int rc = lv2_to_errno(sysMutexCreate(&id, &attr));
  if (rc == 0) *mutex = (pthread_mutex_t)id;
  return rc;
}

/* Give a statically initialised mutex its lv2 object; one racing caller wins. */
static int mutex_materialise(pthread_mutex_t *mutex) {
  if (__atomic_load_n(mutex, __ATOMIC_ACQUIRE) != ID_NONE) return 0;
  pthread_mutex_t fresh = 0;
  int rc = mutex_create(&fresh, 0);
  if (rc != 0) return rc;
  pthread_mutex_t expected = ID_NONE;
  if (!__atomic_compare_exchange_n(mutex, &expected, fresh, 0, __ATOMIC_ACQ_REL,
                                   __ATOMIC_ACQUIRE)) {
    (void)sysMutexDestroy((sys_mutex_t)fresh);
  }
  return 0;
}

int pthread_mutexattr_init(pthread_mutexattr_t *attr) {
  memset(attr, 0, sizeof(*attr));
  attr->is_initialized = 1;
  attr->type = PTHREAD_MUTEX_NORMAL;
  return 0;
}

int pthread_mutexattr_destroy(pthread_mutexattr_t *attr) {
  attr->is_initialized = 0;
  return 0;
}

int pthread_mutexattr_settype(pthread_mutexattr_t *attr, int kind) {
  attr->type = kind;
  return 0;
}

int pthread_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attr) {
  return mutex_create(mutex, (attr != NULL) &&
                                 (attr->type == PTHREAD_MUTEX_RECURSIVE));
}

int pthread_mutex_destroy(pthread_mutex_t *mutex) {
  if (*mutex == ID_NONE) return 0;
  int rc = lv2_to_errno(sysMutexDestroy((sys_mutex_t)*mutex));
  if (rc == 0) *mutex = ID_NONE;
  return rc;
}

int pthread_mutex_lock(pthread_mutex_t *mutex) {
  int rc = mutex_materialise(mutex);
  return (rc != 0) ? rc : lv2_to_errno(sysMutexLock((sys_mutex_t)*mutex, 0));
}

int pthread_mutex_timedlock(pthread_mutex_t *mutex,
                            const struct timespec *deadline) {
  int rc = mutex_materialise(mutex);
  return (rc != 0) ? rc
                   : lv2_to_errno(sysMutexLock((sys_mutex_t)*mutex, usec_until(deadline)));
}

int pthread_mutex_trylock(pthread_mutex_t *mutex) {
  int rc = mutex_materialise(mutex);
  return (rc != 0) ? rc : lv2_to_errno(sysMutexTryLock((sys_mutex_t)*mutex));
}

int pthread_mutex_unlock(pthread_mutex_t *mutex) {
  return lv2_to_errno(sysMutexUnlock((sys_mutex_t)*mutex));
}

/*===========================================================================*
 * CONDITION VARIABLE
 *
 * lv2 ties a condition variable to its mutex at creation, POSIX only at the
 * first wait: create it there, while the caller holds the mutex.  A signal
 * before that has no waiter to wake and is correctly dropped.
 *===========================================================================*/

int pthread_cond_init(pthread_cond_t *cond, const pthread_condattr_t *attr) {
  (void)attr;
  *cond = ID_NONE;
  return 0;
}

int pthread_cond_destroy(pthread_cond_t *cond) {
  if (*cond == ID_NONE) return 0;
  int rc = lv2_to_errno(sysCondDestroy(*cond));
  if (rc == 0) *cond = ID_NONE;
  return rc;
}

static int cond_wait(pthread_cond_t *cond, pthread_mutex_t *mutex, u64 usec) {
  if (__atomic_load_n(cond, __ATOMIC_ACQUIRE) == ID_NONE) {
    sys_cond_attr_t attr;
    sys_cond_t id = 0;
    memset(&attr, 0, sizeof(attr));
    sysCondAttrInitialize(attr);
    int rc = lv2_to_errno(sysCondCreate(&id, (sys_mutex_t)*mutex, &attr));
    if (rc != 0) return rc;
    __atomic_store_n(cond, (pthread_cond_t)id, __ATOMIC_RELEASE);
  }
  return lv2_to_errno(sysCondWait(*cond, usec));
}

int pthread_cond_wait(pthread_cond_t *cond, pthread_mutex_t *mutex) {
  return cond_wait(cond, mutex, 0);
}

int pthread_cond_timedwait(pthread_cond_t *cond, pthread_mutex_t *mutex,
                           const struct timespec *deadline) {
  return cond_wait(cond, mutex, usec_until(deadline));
}

int pthread_cond_signal(pthread_cond_t *cond) {
  pthread_cond_t id = __atomic_load_n(cond, __ATOMIC_ACQUIRE);
  return (id == ID_NONE) ? 0 : lv2_to_errno(sysCondSignal(id));
}

int pthread_cond_broadcast(pthread_cond_t *cond) {
  pthread_cond_t id = __atomic_load_n(cond, __ATOMIC_ACQUIRE);
  return (id == ID_NONE) ? 0 : lv2_to_errno(sysCondBroadcast(id));
}

/*===========================================================================*
 * THREADS
 *===========================================================================*/

typedef struct {
  void *(*routine)(void *);
  void *arg;
} thread_start_t;

#ifdef PS3_PLUGIN
/* A module has no thread-local storage, so newlib would share one errno among
 * all threads.  Keep its state on each thread's stack and find it by r13, the
 * thread's own pointer.  The linker sends __getreent() here (--wrap). */
#define THREADS_MAX 16
static struct {
  uintptr_t owner;
  struct _reent *state;
} g_threads[THREADS_MAX];
static int g_thread_count;

struct _reent *__real___getreent(void);
struct _reent *__wrap___getreent(void);

static uintptr_t thread_pointer(void) {
  uintptr_t r13;
  __asm__("mr %0, 13" : "=r"(r13));
  return r13;
}

struct _reent *__wrap___getreent(void) {
  uintptr_t self = thread_pointer();
  for (int i = 0; i < THREADS_MAX; i++) {
    if (__atomic_load_n(&g_threads[i].owner, __ATOMIC_ACQUIRE) == self) {
      return g_threads[i].state;
    }
  }
  return __real___getreent();
}

static void thread_state_set(struct _reent *state) {
  static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  uintptr_t self = thread_pointer();
  uintptr_t from = (state != NULL) ? 0U : self;
  (void)pthread_mutex_lock(&lock);
  for (int i = 0; i < THREADS_MAX; i++) {
    if (g_threads[i].owner != from) continue;
    g_threads[i].state = state;
    __atomic_store_n(&g_threads[i].owner, (state != NULL) ? self : 0U,
                     __ATOMIC_RELEASE);
    break;
  }
  (void)pthread_mutex_unlock(&lock);
}

int ps3_thread_count(void) {
  return __atomic_load_n(&g_thread_count, __ATOMIC_ACQUIRE);
}
#endif

static void thread_entry(void *opaque) {
#ifdef PS3_PLUGIN
  struct _reent state;
  _REENT_INIT_PTR(&state);
  thread_state_set(&state);
#endif
  thread_start_t start = *(thread_start_t *)opaque;
  free(opaque);
  void *result = start.routine(start.arg);
#ifdef PS3_PLUGIN
  thread_state_set(NULL);
  (void)__atomic_sub_fetch(&g_thread_count, 1, __ATOMIC_ACQ_REL);
#endif
  sysThreadExit((u64)(uintptr_t)result);
}

int pthread_attr_init(pthread_attr_t *attr) {
  memset(attr, 0, sizeof(*attr));
  attr->is_initialized = 1;
  attr->detachstate = PTHREAD_CREATE_JOINABLE;
  attr->stacksize = (int)THREAD_STACK_DEFAULT;
  return 0;
}

int pthread_attr_destroy(pthread_attr_t *attr) {
  attr->is_initialized = 0;
  return 0;
}

int pthread_attr_setstacksize(pthread_attr_t *attr, size_t size) {
  attr->stacksize = (int)size;
  return 0;
}

int pthread_attr_setdetachstate(pthread_attr_t *attr, int state) {
  attr->detachstate = state;
  return 0;
}

int pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                   void *(*routine)(void *), void *arg) {
  size_t stack = THREAD_STACK_DEFAULT;
  u64 flags = THREAD_JOINABLE;
  if (attr != NULL) {
    if (attr->stacksize > 0) stack = (size_t)attr->stacksize;
    if (attr->detachstate == PTHREAD_CREATE_DETACHED) flags = 0;
  }

  thread_start_t *start = malloc(sizeof(*start));
  if (start == NULL) return ENOMEM;
  start->routine = routine;
  start->arg = arg;

  sys_ppu_thread_t id = 0;
  char name[] = "zftpd";
#ifdef PS3_PLUGIN
  (void)__atomic_add_fetch(&g_thread_count, 1, __ATOMIC_ACQ_REL);
#endif
  s32 rc = sysThreadCreate(&id, thread_entry, start, THREAD_PRIORITY, stack,
                           flags, name);
  if (rc != 0) {
#ifdef PS3_PLUGIN
    (void)__atomic_sub_fetch(&g_thread_count, 1, __ATOMIC_ACQ_REL);
#endif
    free(start);
    return lv2_to_errno(rc);
  }
  *thread = (pthread_t)id;
  return 0;
}

int pthread_join(pthread_t thread, void **value) {
  u64 result = 0;
  int rc = lv2_to_errno(sysThreadJoin(thread, &result));
  if ((rc == 0) && (value != NULL)) *value = (void *)(uintptr_t)result;
  return rc;
}

int pthread_detach(pthread_t thread) {
  return lv2_to_errno(sysThreadDetach(thread));
}

pthread_t pthread_self(void) {
  sys_ppu_thread_t id = 0;
  (void)sysThreadGetId(&id);
  return (pthread_t)id;
}

int pthread_once(pthread_once_t *once, void (*routine)(void)) {
  enum { ONCE_NEW, ONCE_RUNNING, ONCE_DONE };
  int state = ONCE_NEW;
  if (__atomic_compare_exchange_n(&once->init_executed, &state, ONCE_RUNNING, 0,
                                  __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
    routine();
    __atomic_store_n(&once->init_executed, ONCE_DONE, __ATOMIC_RELEASE);
    return 0;
  }
  while (__atomic_load_n(&once->init_executed, __ATOMIC_ACQUIRE) != ONCE_DONE) {
    (void)sysUsleep(100);
  }
  return 0;
}

/*===========================================================================*
 * CLOCKS
 *===========================================================================*/

int clock_gettime(clockid_t clock, struct timespec *out) {
  if (clock == CLOCK_MONOTONIC) {
    u64 frequency = sysGetTimebaseFrequency();
    u64 ticks = __builtin_ppc_get_timebase();
    out->tv_sec = (time_t)(ticks / frequency);
    out->tv_nsec = (long)((ticks % frequency) * 1000000000ULL / frequency);
    return 0;
  }
  u64 sec = 0;
  u64 nsec = 0;
  if (sysGetCurrentTime(&sec, &nsec) != 0) {
    errno = EINVAL;
    return -1;
  }
  out->tv_sec = (time_t)sec;
  out->tv_nsec = (long)nsec;
  return 0;
}

int nanosleep(const struct timespec *request, struct timespec *remaining) {
  if (remaining != NULL) memset(remaining, 0, sizeof(*remaining));
  if (request->tv_sec > 0) (void)sysSleep((u32)request->tv_sec);
  if (request->tv_nsec > 0) {
    (void)sysUsleep((u32)((request->tv_nsec + 999) / 1000));
  }
  return 0;
}

int ps3_snprintf(char *out, size_t size, const char *format, ...) {
  char fixed[1024];
  size_t used = 0U;
  int in_conversion = 0;
  for (const char *p = format; *p != '\0'; p++) {
    if (used + 1U >= sizeof(fixed)) {
      errno = EOVERFLOW;
      return -1;
    }
    char c = *p;
    if (in_conversion == 0) {
      in_conversion = (c == '%');
    } else if (strchr("0123456789.*-+ #", c) == NULL) {
      if (c == 'z') c = 'l';
      in_conversion = 0;
    }
    fixed[used++] = c;
  }
  fixed[used] = '\0';

  va_list args;
  va_start(args, format);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
  int length = vsnprintf(out, size, fixed, args);
#pragma GCC diagnostic pop
  va_end(args);
  return length;
}

/* lv2 offers no way to signal another process. */
int kill(pid_t pid, int signal_number) {
  (void)pid;
  (void)signal_number;
  errno = ENOSYS;
  return -1;
}

/*===========================================================================*
 * PIPES
 *
 * lv2 has none, and poll() only takes sockets: use a loopback datagram pair.
 *===========================================================================*/

int pipe(int fds[2]) {
  struct sockaddr_in address;
  socklen_t length = sizeof(address);
  memset(&address, 0, sizeof(address));
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

  fds[0] = socket(AF_INET, SOCK_DGRAM, 0);
  fds[1] = socket(AF_INET, SOCK_DGRAM, 0);
  if ((fds[0] >= 0) && (fds[1] >= 0) &&
      (bind(fds[0], (struct sockaddr *)&address, sizeof(address)) == 0) &&
      (getsockname(fds[0], (struct sockaddr *)&address, &length) == 0) &&
      (connect(fds[1], (struct sockaddr *)&address, sizeof(address)) == 0)) {
    return 0;
  }
  int saved = errno;
  if (fds[0] >= 0) (void)close(fds[0]);
  if (fds[1] >= 0) (void)close(fds[1]);
  errno = saved;
  return -1;
}

/*===========================================================================*
 * FILES
 *===========================================================================*/

/* PSL1GHT leaves these at 0; the archive code insists on a single link and the
 * folder sizes are counted in blocks. */
static void complete_stat(struct stat *st) {
  st->st_nlink = 1;
  st->st_blocks = (st->st_size + 511) / 512;
}

/* CellFS exposes no symbolic links to applications. */
int lstat(const char *path, struct stat *st) {
  int rc = stat(path, st);
  if (rc == 0) complete_stat(st);
  return rc;
}

#undef fstat
int ps3_fstat(int fd, struct stat *st) {
  int rc = fstat(fd, st);
  if (rc == 0) complete_stat(st);
  return rc;
}

/* open() has already applied the mode; lv2 only changes it by path. */
int fchmod(int fd, mode_t mode) {
  (void)fd;
  (void)mode;
  errno = ENOSYS;
  return -1;
}

ssize_t readlink(const char *path, char *buffer, size_t size) {
  (void)path;
  (void)buffer;
  (void)size;
  errno = EINVAL;
  return -1;
}

int symlink(const char *target, const char *path) {
  (void)target;
  (void)path;
  errno = ENOSYS;
  return -1;
}

#undef rename
int ps3_rename(const char *from, const char *to) {
  if (rename(from, to) == 0) return 0;
  struct stat st;
  if ((errno != EEXIST) || (strcmp(from, to) == 0)) return -1;
  if ((stat(to, &st) != 0) || !S_ISREG(st.st_mode)) {
    errno = EEXIST;
    return -1;
  }

  /* Keep the old file until the new one is in place. */
  char old[1024];
  int length = snprintf(old, sizeof(old), "%s.zftpd-old", to);
  if ((length < 0) || ((size_t)length >= sizeof(old))) {
    errno = ENAMETOOLONG;
    return -1;
  }
  if (rename(to, old) != 0) return -1;
  if (rename(from, to) != 0) {
    int saved = errno;
    (void)rename(old, to);
    errno = saved;
    return -1;
  }
  (void)unlink(old);
  return 0;
}

/* lv2 has no positional read: the lock keeps threads that share a descriptor
 * from moving it between the seek and the read.
 * shortcut: one lock serialises every reader, make it per descriptor if
 * parallel transfers from different drives turn out slow. */
ssize_t pread(int fd, void *buffer, size_t count, off_t offset) {
  static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  if (pthread_mutex_lock(&lock) != 0) {
    errno = EAGAIN;
    return -1;
  }
  ssize_t result = -1;
  if (lseek(fd, offset, SEEK_SET) >= 0) result = read(fd, buffer, count);
  int saved = errno;
  (void)pthread_mutex_unlock(&lock);
  errno = saved;
  return result;
}

#ifndef PS3_PLUGIN
static s32 g_fs_module = -1;
static void load_fs_module(void) { g_fs_module = sysModuleLoad(SYSMODULE_FS); }
#endif

int statvfs(const char *path, struct statvfs *out) {
  u32 block = 0;
  u64 free_blocks = 0;
  memset(out, 0, sizeof(*out));
#ifndef PS3_PLUGIN
  /* sysFsGetFreeSize() lives in a module that a program must load: without it
   * the caller never returns (#24).  RPCS3 does not need it. */
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  (void)pthread_once(&once, load_fs_module);
  if (g_fs_module != 0) {
    errno = ENOSYS;
    return -1;
  }
#endif
  if ((sysFsGetFreeSize(path, &block, &free_blocks) != 0) || (block == 0U)) {
    errno = ENOSYS;
    return -1;
  }
  out->f_bsize = block;
  out->f_frsize = block;
  out->f_bfree = free_blocks;
  out->f_bavail = free_blocks;

  /* sys_fs_disk_free: device size and free space, both in bytes. */
  u64 total = 0;
  u64 available = 0;
  lv2syscall3(840, (u64)(uintptr_t)path, (u64)(uintptr_t)&total,
              (u64)(uintptr_t)&available);
  out->f_blocks = total / block;
  if (((s32)p1 != 0) || (out->f_blocks < free_blocks)) out->f_blocks = free_blocks;
  return 0;
}

/*===========================================================================*
 * TRAFFIC COUNTERS
 *
 * The linker sends our own calls through these wrappers (--wrap, see the
 * Makefile): one place sees both the FTP and the web traffic.
 *===========================================================================*/

atomic_uint_fast64_t ps3_net_sent = ATOMIC_VAR_INIT(0);
atomic_uint_fast64_t ps3_net_received = ATOMIC_VAR_INIT(0);

ssize_t __real_send(int fd, const void *data, size_t size, int flags);
ssize_t __real_recv(int fd, void *data, size_t size, int flags);
ssize_t __real_read(int fd, void *data, size_t size);
ssize_t __wrap_send(int fd, const void *data, size_t size, int flags);
ssize_t __wrap_recv(int fd, void *data, size_t size, int flags);
ssize_t __wrap_read(int fd, void *data, size_t size);

ssize_t __wrap_send(int fd, const void *data, size_t size, int flags) {
  ssize_t done = __real_send(fd, data, size, flags);
  if (done > 0) atomic_fetch_add(&ps3_net_sent, (uint64_t)done);
  return done;
}

ssize_t __wrap_recv(int fd, void *data, size_t size, int flags) {
  ssize_t done = __real_recv(fd, data, size, flags);
  if (done > 0) atomic_fetch_add(&ps3_net_received, (uint64_t)done);
  return done;
}

ssize_t __wrap_read(int fd, void *data, size_t size) {
  ssize_t done = __real_read(fd, data, size);
  if ((done > 0) && ((fd & SOCKET_FD_MASK) != 0)) {
    atomic_fetch_add(&ps3_net_received, (uint64_t)done);
  }
  return done;
}
