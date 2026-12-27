/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

/**
 * @file ps3_ui.c
 * @brief The zftpd screen: addresses, live speed, clients, storage and links
 */

#include "ps3_ui.h"
#include "ftp_config.h"
#include "ftp_server.h"
#include "http_config.h"
#include "pal_network.h"
#include "ps3_background.h"
#include "ps3_qr.h"
#include "ps3_screen.h"
#include "ps3_watch.h"

#include <stdatomic.h>
#include <string.h>
#include <sys/statvfs.h>

#define WHITE 0xF4FAFD
#define MUTED 0xA9C4D6
#define ACCENT 0x5FF0DC
#define SENT 0x8FB8FF
#define WARNING 0xFFC861
#define PANEL 0x051A3A

#define LINK_SIDE 29
extern const uint8_t ps3_link_codes[] __asm__("ps3_link_codes");
__asm__(".section .rodata\n.balign 8\nps3_link_codes:\n.incbin \"assets/ps3/qr.bin\"\n.previous\n");

#define TICK_MS 500U
#define HISTORY 60
#define DIM_AFTER_MS (3U * 60U * 1000U) /* spares screens that burn in */

typedef struct {
  char ip[INET_ADDRSTRLEN];
  uint64_t bytes_in, bytes_out; /* seen at the last tick */
  uint32_t rate_in, rate_out;   /* bytes per second */
} client_t;

typedef struct {
  const char *path;
  const char *name;
  uint64_t total, available;
} drive_t;

static client_t g_clients[FTP_MAX_SESSIONS];
static drive_t g_drives[] = {{"/dev_hdd0", "Internal drive", 0, 0},
                             {"/dev_usb000", "USB 1", 0, 0},
                             {"/dev_usb001", "USB 2", 0, 0},
                             {"/dev_usb002", "USB 3", 0, 0},
                             {"/dev_usb003", "USB 4", 0, 0},
                             {"/dev_usb006", "USB 5", 0, 0},
                             {"/dev_usb007", "USB 6", 0, 0}};
static char g_ip[INET_ADDRSTRLEN];
static uint64_t g_total_in, g_total_out;
static uint32_t g_rate_in[HISTORY], g_rate_out[HISTORY]; /* newest last */
static int g_background;     /* the server runs in the XMB, not here */
static int g_can_background; /* the plugin loader is there */
static enum {
  ASK_NOTHING,
  ASK_QUIT,
  ASK_DISCONNECT,
  ASK_BACKGROUND,
  ASK_STOP_BACKGROUND
} g_question;

static uint64_t now_ms(void) {
  struct timespec now;
  (void)clock_gettime(CLOCK_MONOTONIC, &now);
  return (uint64_t)now.tv_sec * 1000U + (uint64_t)now.tv_nsec / 1000000U;
}

static const char *bytes_text(char *out, size_t size, uint64_t bytes,
                              const char *suffix) {
  static const char *const units[] = {"B", "KB", "MB", "GB", "TB"};
  double value = (double)bytes;
  size_t unit = 0;
  while ((value >= 1000.0) && (unit < 4U)) {
    value /= 1024.0;
    unit++;
  }
  (void)snprintf(out, size, ((unit < 2U) || (value >= 100.0)) ? "%.0f %s%s" : "%.1f %s%s",
                 value, units[unit], suffix);
  return out;
}

/*===========================================================================*
 * DATA
 *===========================================================================*/

static uint32_t rate(uint64_t now, uint64_t before, uint64_t elapsed) {
  /* A new session in the same slot starts again from 0. */
  return ((now < before) || (elapsed == 0U)) ? 0U
                                             : (uint32_t)((now - before) * 1000U / elapsed);
}

static void collect(ftp_server_context_t *server, uint64_t elapsed) {
  static unsigned tick = 0;
  if ((tick++ % 10U) == 0U) { /* every 5 seconds: cables and drives move */
    g_can_background = (ps3_step(STEP_LOADER) != 0) && (server != NULL) &&
                       (ps3_background_available() != 0);
    if ((ps3_step(STEP_ADDRESS) == 0) ||
        (pal_network_get_primary_ip(g_ip, sizeof(g_ip)) != FTP_OK)) {
      g_ip[0] = '\0';
    }
    if (strcmp(g_ip, "0.0.0.0") == 0) g_ip[0] = '\0';
    int readable = ps3_step(STEP_DRIVES);
    for (size_t i = 0; i < sizeof(g_drives) / sizeof(g_drives[0]); i++) {
      struct statvfs fs;
      int found = (readable != 0) && statvfs(g_drives[i].path, &fs) == 0;
      g_drives[i].total = found ? (uint64_t)fs.f_blocks * fs.f_frsize : 0U;
      g_drives[i].available = found ? (uint64_t)fs.f_bavail * fs.f_frsize : 0U;
    }
  }

  uint64_t in = atomic_load(&ps3_net_received), out = atomic_load(&ps3_net_sent);
  memmove(g_rate_in, g_rate_in + 1, sizeof(g_rate_in) - sizeof(g_rate_in[0]));
  memmove(g_rate_out, g_rate_out + 1, sizeof(g_rate_out) - sizeof(g_rate_out[0]));
  g_rate_in[HISTORY - 1] = rate(in, g_total_in, elapsed);
  g_rate_out[HISTORY - 1] = rate(out, g_total_out, elapsed);
  g_total_in = in;
  g_total_out = out;

  if ((ps3_step(STEP_CLIENTS) == 0) || (server == NULL)) return;
  (void)pthread_mutex_lock(&server->session_lock);
  for (size_t i = 0; i < FTP_MAX_SESSIONS; i++) {
    ftp_session_t *session = &server->sessions[i];
    client_t *client = &g_clients[i];
    int state = atomic_load(&session->state);
    if ((state == FTP_STATE_INIT) || (state == FTP_STATE_TERMINATING)) {
      memset(client, 0, sizeof(*client));
      continue;
    }
    memcpy(client->ip, session->client_ip, sizeof(client->ip));
    client->ip[sizeof(client->ip) - 1U] = '\0';
    uint64_t got = atomic_load(&session->stats.bytes_received);
    uint64_t gave = atomic_load(&session->stats.bytes_sent);
    client->rate_in = rate(got, client->bytes_in, elapsed);
    client->rate_out = rate(gave, client->bytes_out, elapsed);
    client->bytes_in = got;
    client->bytes_out = gave;
  }
  (void)pthread_mutex_unlock(&server->session_lock);
}

static unsigned client_count(void) {
  unsigned count = 0;
  for (size_t i = 0; i < FTP_MAX_SESSIONS; i++) {
    if (g_clients[i].ip[0] != '\0') count++;
  }
  return count;
}

/* The web page asks for news every few seconds: that is not a transfer. */
static int transfer_running(void) {
  for (int i = HISTORY - 4; i < HISTORY; i++) {
    if ((g_rate_in[i] > 64U * 1024U) || (g_rate_out[i] > 64U * 1024U)) return 1;
  }
  return 0;
}

/*===========================================================================*
 * PICTURE
 *===========================================================================*/

static void panel(int x, int y, int w, int h, const char *title) {
  ps3_draw_rect(x, y, w, h, 18, PANEL, 150);
  ps3_draw_text(x + 24, y + 12, 20, WHITE, title);
}

static void text_centered(int x, int y, int size, uint32_t color, const char *text) {
  ps3_draw_text(x - ps3_text_width(size, text) / 2, y, size, color, text);
}

static void text_right(int x, int y, int size, uint32_t color, const char *text) {
  ps3_draw_text(x - ps3_text_width(size, text), y, size, color, text);
}

static void draw_header(int healthy) {
  ps3_draw_logo(60, 26, 92);
  ps3_draw_text(168, 26, 42, WHITE, "zftpd");
  ps3_draw_text(170, 82, 18, MUTED, "Version " RELEASE_VERSION " for PlayStation 3");

  const char *text = (healthy == 0)       ? "Not working"
                     : (g_ip[0] == '\0')  ? "No network"
                     : g_background       ? "In background"
                     : transfer_running() ? "Transferring"
                                          : "Ready";
  uint32_t color = ((healthy == 0) || (g_ip[0] == '\0')) ? WARNING : ACCENT;
  int width = ps3_text_width(20, text) + 62;
  ps3_draw_rect(1216 - width, 48, width, 44, 22, PANEL, 170);
  ps3_draw_rect(1216 - width + 20, 64, 12, 12, 6, color, 255);
  ps3_draw_text(1216 - width + 42, 55, 20, WHITE, text);
}

static void draw_connect(int web_running, const char *error) {
  panel(64, 132, 640, 236, "Connect from your PC or phone");
  if ((error != NULL) || (g_ip[0] == '\0')) {
    ps3_draw_text(88, 196, 28, WARNING,
                  (error != NULL) ? error : "This PS3 is not on a network");
    ps3_draw_text(88, 244, 20, MUTED,
                  (error != NULL) ? "Quit and start zftpd again."
                                  : "Connect a cable or Wi-Fi: the address will appear here.");
    return;
  }
  char text[64];
  ps3_draw_text(88, 178, 18, MUTED, "In a browser");
  if (g_background) web_running = 0;
#if ENABLE_ZHTTPD
  (void)snprintf(text, sizeof(text), "http://%s:%u", g_ip, (unsigned)HTTP_DEFAULT_PORT);
  ps3_draw_text(88, 202, 32, (web_running != 0) ? ACCENT : WARNING,
                (web_running != 0) ? text
                : g_background     ? "Off while in background"
                                   : "The web page did not start");
  uint8_t code[PS3_QR_SIDE * PS3_QR_SIDE];
  if ((web_running != 0) && (ps3_qr_encode(text, code) == 0)) {
    ps3_draw_qr(524, 156, 158, code, PS3_QR_SIDE);
    text_centered(603, 317, 18, MUTED, "Scan to open");
  }
#else
  (void)web_running;
  ps3_draw_text(88, 206, 28, MUTED, "Not included in this version");
#endif
  ps3_draw_text(88, 270, 18, MUTED, "In an FTP app");
  int width = ps3_draw_text(88, 294, 32, ACCENT, g_ip);
  (void)snprintf(text, sizeof(text), "port %u", (unsigned)FTP_DEFAULT_PORT);
  ps3_draw_text(88 + width + 18, 300, 26, WHITE, text);
}

static void draw_speed(void) {
  char text[32];
  panel(728, 132, 488, 236, "Transfer speed");
  const uint64_t totals[2] = {g_total_in, g_total_out};
  uint32_t *const rates[2] = {g_rate_in, g_rate_out};
  static const uint32_t colors[2] = {ACCENT, SENT};
  static const char *const names[2] = {GLYPH_DOWN "To the PS3", GLYPH_UP "From the PS3"};
  uint32_t peak = 1024U * 1024U;
  for (int i = 0; i < HISTORY; i++) {
    if (g_rate_in[i] > peak) peak = g_rate_in[i];
    if (g_rate_out[i] > peak) peak = g_rate_out[i];
  }
  for (int side = 0; side < 2; side++) {
    int x = 752 + side * 228;
    ps3_draw_text(x, 172, 18, colors[side], names[side]);
    ps3_draw_text(x, 194, 32, WHITE,
                  bytes_text(text, sizeof(text), rates[side][HISTORY - 1], "/s"));
    ps3_draw_text(x, 238, 16, MUTED,
                  bytes_text(text, sizeof(text), totals[side], " in total"));
    /* Filled curve, with a line on top; older values fade away. */
    int last = -1;
    for (int i = 0; i < 204; i++) {
      int at = i * (HISTORY - 1), left = at / 204, part = at % 204;
      uint64_t value = ((uint64_t)rates[side][left] * (uint64_t)(204 - part) +
                        (uint64_t)rates[side][left + 1] * (uint64_t)part) / 204U;
      int tall = (int)(value * 72U / peak);
      if (tall > 0) ps3_draw_rect(x + i, 352 - tall, 1, tall, 0, colors[side], 30 + i / 4);
      /* Joined to the previous column, however steep the curve. */
      int low = ((last >= 0) && (last < tall)) ? last : tall;
      int high = (last > tall) ? last : tall;
      ps3_draw_rect(x + i, 350 - high, 1, high - low + 3, 0, colors[side],
                    110 + i * 7 / 10);
      last = tall;
    }
  }
}

static void draw_clients(void) {
  char text[48], speed[24];
  unsigned count = client_count();
  int row = 0;
  (void)snprintf(text, sizeof(text), (count != 0U) ? "FTP clients: %u" : "FTP clients", count);
  panel(64, 392, 308, 228, text);
  if (count == 0U) {
    ps3_draw_text(88, 440, 18, MUTED,
                  g_background ? "Not counted in background." : "Nobody is connected.");
    return;
  }
  for (size_t i = 0; (i < FTP_MAX_SESSIONS) && (row < 3); i++) {
    const client_t *client = &g_clients[i];
    if (client->ip[0] == '\0') continue;
    int y = 434 + row++ * 56;
    int receiving = client->rate_in >= client->rate_out;
    uint32_t fastest = receiving ? client->rate_in : client->rate_out;
    ps3_draw_text(88, y, 20, WHITE, client->ip);
    if (fastest > 0U) {
      (void)snprintf(text, sizeof(text), "%s%s", receiving ? GLYPH_DOWN : GLYPH_UP,
                     bytes_text(speed, sizeof(speed), fastest, "/s"));
      ps3_draw_text(86, y + 24, 18, receiving ? ACCENT : SENT, text);
    } else {
      ps3_draw_text(88, y + 24, 18, MUTED, "Connected");
    }
  }
  if (count > 3U) {
    (void)snprintf(text, sizeof(text), "+%u", count - 3U);
    text_right(348, 404, 20, MUTED, text);
  }
}

static void draw_storage(void) {
  int row = 0;
  panel(396, 392, 308, 228, "Storage");
  for (size_t i = 0; (i < sizeof(g_drives) / sizeof(g_drives[0])) && (row < 3); i++) {
    const drive_t *drive = &g_drives[i];
    if (drive->total == 0U) continue;
    char text[32];
    int y = 434 + row++ * 58;
    int used = (int)((drive->total - drive->available) * 260U / drive->total);
    ps3_draw_text(420, y, 18, WHITE, drive->name);
    text_right(680, y, 18, MUTED,
               bytes_text(text, sizeof(text), drive->available, " free"));
    ps3_draw_rect(420, y + 30, 260, 8, 4, WHITE, 45);
    if (used >= 8) {
      ps3_draw_rect(420, y + 30, used, 8, 4,
                    (drive->available < drive->total / 20U) ? WARNING : ACCENT, 255);
    }
  }
}

static void draw_support(void) {
  /* Same order as LINKS in tools/make_ps3_assets.py. */
  static const char *const names[] = {"Donate", "GitHub", "Follow on X"};
  panel(728, 392, 488, 228, "Support zftpd");
  for (int i = 0; i < 3; i++) {
    int x = 742 + i * 156;
    ps3_draw_qr(x, 434, 148, ps3_link_codes + i * LINK_SIDE * LINK_SIDE, LINK_SIDE);
    text_centered(x + 74, 587, 18, WHITE, names[i]);
  }
}

static void draw_hints(void) {
  int x = 64;
  if (client_count() != 0U) {
    x += ps3_draw_text(x, 642, 22, WHITE, GLYPH_TRIANGLE " Disconnect clients") + 44;
  }
  if (g_background || g_can_background) {
    x += ps3_draw_text(x, 642, 22, WHITE,
                       g_background ? GLYPH_SQUARE " Stop background"
                                    : GLYPH_SQUARE " Run in background") + 44;
  }
  x += ps3_draw_text(x, 642, 22, WHITE, GLYPH_CIRCLE " Quit") + 44;
  ps3_draw_text(x, 644, 20, MUTED,
                g_background       ? "FTP stays on after you quit, also in games."
                : g_can_background ? ""
                                   : "Keep zftpd open while you transfer files.");
}

static void draw_question(void) {
  static const struct {
    const char *title, *note, *answers;
  } questions[] = {
      [ASK_QUIT] = {"Stop zftpd and quit?", "Your files will no longer be reachable.",
                    GLYPH_CROSS " Quit        " GLYPH_CIRCLE " Stay"},
      [ASK_DISCONNECT] = {"Disconnect every FTP client?",
                          "They can connect again at any time.",
                          GLYPH_CROSS " Disconnect        " GLYPH_CIRCLE " Cancel"},
      [ASK_BACKGROUND] = {"Run FTP in the background?",
                          "zftpd closes and FTP stays on, also during games.",
                          GLYPH_CROSS " Run        " GLYPH_CIRCLE " Cancel"},
      [ASK_STOP_BACKGROUND] = {"Stop FTP in the background?",
                               "Transfers in progress will be interrupted.",
                               GLYPH_CROSS " Stop        " GLYPH_CIRCLE " Cancel"},
  };
  ps3_draw_rect(0, 0, SCREEN_W, SCREEN_H, 0, 0x000000, 150);
  ps3_draw_rect(290, 250, 700, 220, 24, 0x0B3A6B, 255);
  text_centered(640, 278, 30, WHITE, questions[g_question].title);
  text_centered(640, 326, 20, transfer_running() ? WARNING : MUTED,
                transfer_running() ? "The transfer in progress will be interrupted."
                                   : questions[g_question].note);
  text_centered(640, 396, 24, WHITE, questions[g_question].answers);
}

ps3_ui_choice_t ps3_ui_update(ftp_server_context_t *server, int web_running,
                              const char *error) {
  static uint64_t last_tick = 0, last_press = 0;
  static int changed = 1;
  uint64_t now = now_ms();
  if (last_press == 0U) last_press = now;
  g_background = (server == NULL) && (error == NULL);

  unsigned buttons = (ps3_step(STEP_CONTROLLER) != 0) ? ps3_screen_buttons() : 0U;
  if (buttons != 0U) {
    int asleep = now - last_press >= DIM_AFTER_MS;
    last_press = now;
    changed = 1;
    if (asleep) {
      buttons = 0; /* the first press only lights the screen up */
    } else if (g_question == ASK_NOTHING) {
      if ((buttons & BUTTON_CIRCLE) != 0U) {
        if (g_background) return PS3_UI_QUIT; /* stops nothing */
        g_question = ASK_QUIT;
      }
      if ((buttons & BUTTON_SQUARE) != 0U) {
        if (g_background) g_question = ASK_STOP_BACKGROUND;
        if (g_can_background) g_question = ASK_BACKGROUND;
      }
      if (((buttons & BUTTON_TRIANGLE) != 0U) && (client_count() != 0U)) {
        g_question = ASK_DISCONNECT;
      }
    } else if ((buttons & BUTTON_CROSS) != 0U) {
      int question = g_question;
      g_question = ASK_NOTHING;
      if (question == ASK_QUIT) return PS3_UI_QUIT;
      if (question == ASK_BACKGROUND) return PS3_UI_TO_BACKGROUND;
      if (question == ASK_STOP_BACKGROUND) return PS3_UI_STOP_BACKGROUND;
      ftp_server_disconnect_clients(server);
    } else if ((buttons & BUTTON_CIRCLE) != 0U) {
      g_question = ASK_NOTHING;
    }
  }

  if (now - last_tick >= TICK_MS) {
    collect(server, (last_tick == 0U) ? 0U : now - last_tick);
    last_tick = now;
    changed = 1;
  }
  if ((ps3_step(STEP_SHOW) == 0) || (ps3_screen_ready() == 0) || (changed == 0)) {
    return PS3_UI_STAY;
  }
  changed = 0;
  if (ps3_step(STEP_DRAW) == 0) return PS3_UI_STAY;

  ps3_screen_begin();
  draw_header(error == NULL);
  draw_connect(web_running, error);
  draw_speed();
  draw_clients();
  draw_storage();
  draw_support();
  draw_hints();
  if (g_question != ASK_NOTHING) draw_question();
  ps3_screen_end(now - last_press >= DIM_AFTER_MS);
  return PS3_UI_STAY;
}
