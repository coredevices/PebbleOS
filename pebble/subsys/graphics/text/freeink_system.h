/* SPDX-FileCopyrightText: 2026 Justin Mitchell */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

enum {
  FI_MAX_BITMAP = 608
};

typedef struct {
  uint8_t width, height;
  int8_t left, top, advance;
} FreeInkMetrics;

typedef struct {
  uint16_t ranges, count, first, wildcard, characters;
  uint8_t size, color, extension;
} FreeInkFace;

const FreeInkFace *freeink__face(unsigned face);
bool freeink__read(unsigned offset, void *out, size_t length);

int freeink__advance(unsigned face, uint32_t cp);
uint32_t freeink__pair(uint32_t base, uint32_t mark);

// Serialize access to the active group. A null bitmap requests bounds only.
bool freeink__decode(unsigned face, uint32_t cp, FreeInkMetrics *metrics, uint8_t *bitmap,
                     size_t size);
