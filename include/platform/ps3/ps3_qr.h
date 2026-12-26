/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

#ifndef PS3_QR_H
#define PS3_QR_H

#include <stdint.h>

#define PS3_QR_SIDE 25
#define PS3_QR_MAX_TEXT 32

/**
 * Encode a short text as a version 2-L QR code (byte mode, mask 0).
 *
 * @param code  Rows from the top, 1 for a dark module.
 * @return 0, or -1 when the text is longer than PS3_QR_MAX_TEXT bytes.
 */
int ps3_qr_encode(const char *text, uint8_t code[PS3_QR_SIDE * PS3_QR_SIDE]);

#endif /* PS3_QR_H */
