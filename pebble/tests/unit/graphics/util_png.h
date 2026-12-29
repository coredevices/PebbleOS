/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>
#include <string.h>

#include <pbl/util/byteorder.h>

//! A PNG file put together by a test, one chunk at a time
typedef struct {
  uint8_t data[512];
  size_t size;
} TestPng;

//! Appends a chunk; its CRC is left zero, as the decoder does not check it
static inline void test_png_chunk(TestPng *png, const char *type, const void *data,
                                  uint32_t length) {
  const uint32_t be_length = pbl_cpu_to_be32(length);
  memcpy(&png->data[png->size], &be_length, 4);
  memcpy(&png->data[png->size + 4], type, 4);
  memcpy(&png->data[png->size + 8], data, length);
  memset(&png->data[png->size + 8 + length], 0, 4);
  png->size += 12 + length;
}

//! Starts the file with its signature and IHDR
static inline void test_png_begin(TestPng *png, uint32_t width, uint32_t height, uint8_t bit_depth,
                                  uint8_t color_type) {
  const uint32_t size[] = {pbl_cpu_to_be32(width), pbl_cpu_to_be32(height)};
  uint8_t ihdr[13] = {[8] = bit_depth, [9] = color_type};
  memcpy(ihdr, size, sizeof(size));
  memcpy(png->data, "\x89PNG\r\n\x1a\n", 8);
  png->size = 8;
  test_png_chunk(png, "IHDR", ihdr, sizeof(ihdr));
}

//! Appends an fcTL for a frame of the given size at the canvas origin
static inline void test_png_fctl(TestPng *png, uint32_t width, uint32_t height) {
  const uint32_t size[] = {pbl_cpu_to_be32(width), pbl_cpu_to_be32(height)};
  uint8_t fctl[26] = {};
  memcpy(&fctl[4], size, sizeof(size));
  test_png_chunk(png, "fcTL", fctl, sizeof(fctl));
}

//! Appends an acTL for a single frame
static inline void test_png_actl(TestPng *png) {
  const uint8_t actl[8] = {[3] = 1};
  test_png_chunk(png, "acTL", actl, sizeof(actl));
}

//! Appends an IDAT that inflates to num_bytes zero bytes (filter bytes included)
static inline void test_png_idat(TestPng *png, uint8_t num_bytes) {
  // zlib header, one stored block, Adler-32 (not checked)
  uint8_t idat[2 + 5 + UINT8_MAX + 4] = {0x78, 0x01, 0x01, num_bytes, 0x00, ~num_bytes, 0xff};
  test_png_chunk(png, "IDAT", idat, 2 + 5 + num_bytes + 4);
}
