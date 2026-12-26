/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

/**
 * @file ps3_qr.c
 * @brief QR code of the web address
 *
 * shortcut: one version, one mask; a longer text needs more versions.
 */

#include "ps3_qr.h"

#include <string.h>

#define SIDE PS3_QR_SIDE
#define DATA_WORDS 34
#define CHECK_WORDS 10
#define FORMAT_L_MASK0 0x77C4 /* level L and mask 0, with their check bits */

static uint8_t multiply(uint8_t a, uint8_t b) { /* in GF(256), modulo 0x11D */
  int product = 0;
  for (int bit = 7; bit >= 0; bit--) {
    product = (product << 1) ^ ((product >> 7) * 0x11D);
    product ^= ((b >> bit) & 1) * a;
  }
  return (uint8_t)product;
}

static void add_check_words(uint8_t words[DATA_WORDS + CHECK_WORDS]) {
  uint8_t divisor[CHECK_WORDS] = {0};
  uint8_t root = 1;
  divisor[CHECK_WORDS - 1] = 1;
  for (int i = 0; i < CHECK_WORDS; i++) {
    for (int j = 0; j < CHECK_WORDS; j++) {
      divisor[j] = multiply(divisor[j], root);
      if (j + 1 < CHECK_WORDS) divisor[j] ^= divisor[j + 1];
    }
    root = multiply(root, 2);
  }
  uint8_t *rest = words + DATA_WORDS;
  memset(rest, 0, CHECK_WORDS);
  for (int i = 0; i < DATA_WORDS; i++) {
    uint8_t factor = (uint8_t)(words[i] ^ rest[0]);
    memmove(rest, rest + 1, CHECK_WORDS - 1);
    rest[CHECK_WORDS - 1] = 0;
    for (int j = 0; j < CHECK_WORDS; j++) rest[j] ^= multiply(divisor[j], factor);
  }
}

static void square(uint8_t *code, uint8_t *fixed, int cx, int cy, int radius) {
  /* Rings around a centre; the outermost one is the light border. */
  for (int dy = -radius; dy <= radius; dy++) {
    for (int dx = -radius; dx <= radius; dx++) {
      int x = cx + dx, y = cy + dy;
      if ((x < 0) || (x >= SIDE) || (y < 0) || (y >= SIDE)) continue;
      int ax = (dx < 0) ? -dx : dx, ay = (dy < 0) ? -dy : dy;
      int ring = (ax > ay) ? ax : ay;
      code[y * SIDE + x] =
          (radius == 4) ? (uint8_t)((ring != 2) && (ring != 4)) : (uint8_t)(ring != 1);
      fixed[y * SIDE + x] = 1;
    }
  }
}

int ps3_qr_encode(const char *text, uint8_t code[SIDE * SIDE]) {
  size_t length = strlen(text);
  if (length > PS3_QR_MAX_TEXT) return -1;

  /* Mode 4 (bytes), 8 bits of length, the text, 4 bits of end, padding. */
  uint8_t words[DATA_WORDS + CHECK_WORDS] = {0};
  words[0] = (uint8_t)(0x40U | (length >> 4));
  words[1] = (uint8_t)(length << 4);
  for (size_t i = 0; i < length; i++) {
    uint8_t byte = (uint8_t)text[i];
    words[i + 1U] |= (uint8_t)(byte >> 4);
    words[i + 2U] = (uint8_t)(byte << 4);
  }
  for (size_t i = length + 2U; i < DATA_WORDS; i++) {
    words[i] = (((i - length) & 1U) == 0U) ? 0xEC : 0x11;
  }
  add_check_words(words);

  uint8_t fixed[SIDE * SIDE] = {0};
  memset(code, 0, SIDE * SIDE);
  for (int i = 0; i < SIDE; i++) { /* timing lines */
    code[6 * SIDE + i] = code[i * SIDE + 6] = (uint8_t)((i & 1) == 0);
    fixed[6 * SIDE + i] = fixed[i * SIDE + 6] = 1;
  }
  square(code, fixed, 3, 3, 4);
  square(code, fixed, SIDE - 4, 3, 4);
  square(code, fixed, 3, SIDE - 4, 4);
  square(code, fixed, 18, 18, 2);

  for (int i = 0; i < 15; i++) { /* two copies of the format */
    uint8_t bit = (FORMAT_L_MASK0 >> i) & 1;
    int row = (i < 6) ? i : (i < 8) ? i + 1 : SIDE - 15 + i;
    int col = (i < 8) ? SIDE - 1 - i : (i == 8) ? 7 : 14 - i;
    code[row * SIDE + 8] = code[8 * SIDE + col] = bit;
    fixed[row * SIDE + 8] = fixed[8 * SIDE + col] = 1;
  }
  code[(SIDE - 8) * SIDE + 8] = fixed[(SIDE - 8) * SIDE + 8] = 1;

  /* The words go up and down in pairs of columns, from the right. */
  int bit = 0;
  for (int right = SIDE - 1; right > 0; right -= 2) {
    if (right == 6) right = 5; /* skip the timing line */
    for (int step = 0; step < SIDE; step++) {
      int up = ((right + 1) & 2) == 0;
      int y = (up != 0) ? SIDE - 1 - step : step;
      for (int x = right; x > right - 2; x--) {
        if (fixed[y * SIDE + x] != 0U) continue;
        int value = 0; /* the last 7 modules are left over */
        if (bit < (DATA_WORDS + CHECK_WORDS) * 8) {
          value = (words[bit >> 3] >> (7 - (bit & 7))) & 1;
        }
        bit++;
        code[y * SIDE + x] = (uint8_t)(value ^ (((x + y) & 1) == 0));
      }
    }
  }
  return 0;
}
