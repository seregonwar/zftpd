/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

/**
 * @file ps3_screen.h
 * @brief Drawing and controller input
 *
 * Coordinates and sizes are those of a 1280x720 screen, scaled to the video
 * mode in use.  Colours are 0xRRGGBB; alpha goes from 0 to 255.
 */

#ifndef PS3_SCREEN_H
#define PS3_SCREEN_H

#include <stdint.h>

#define SCREEN_W 1280
#define SCREEN_H 720

/* Symbols of the screen font (see tools/make_ps3_assets.py). */
#define GLYPH_TRIANGLE "\177"
#define GLYPH_CIRCLE "\200"
#define GLYPH_CROSS "\201"
#define GLYPH_SQUARE "\202"
#define GLYPH_DOWN "\203"
#define GLYPH_UP "\204"

enum {
  BUTTON_TRIANGLE = 0x10,
  BUTTON_CIRCLE = 0x20,
  BUTTON_CROSS = 0x40,
  BUTTON_SQUARE = 0x80
};

/* Readable over FTP even when nothing shows on the screen. */
#define PS3_LOG_PATH "/dev_hdd0/zftpd-log.txt"
void ps3_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

/** The GPU hangs: only leaving the program frees it.  The next start draws a
 *  simpler screen. */
#define PS3_SCREEN_STUCK 1

/** Take over the display and the controllers.
 *  @return 0 on success, PS3_SCREEN_STUCK, or -1 without a display. */
int ps3_screen_open(void);
void ps3_screen_close(void);

/** Buttons pressed since the last call, on any controller. */
unsigned ps3_screen_buttons(void);

/** Keep the display running; call it often.  @return 1 when a new picture can
 *  be drawn, 0 while the last one is still on its way or without a display. */
int ps3_screen_ready(void);

/** Start an empty picture, or show the finished one over the moving background. */
void ps3_screen_begin(void);
void ps3_screen_end(int dimmed);

void ps3_draw_rect(int x, int y, int w, int h, int radius, uint32_t color,
                   int alpha);
/** @return the width of the text. */
int ps3_draw_text(int x, int y, int size, uint32_t color, const char *text);
int ps3_text_width(int size, const char *text);
void ps3_draw_logo(int x, int y, int size);
/** Draw a QR code of @p side x @p side modules, with its white margin. */
void ps3_draw_qr(int x, int y, int size, const uint8_t *code, int side);

#endif /* PS3_SCREEN_H */
