/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/kernel/compiler.h>

//! This struct is used to either embed bitmap data directly into the software image or when
//! reading resources from SPI flash.
typedef struct PBL_PACKED {
  uint16_t row_size_bytes;
  uint16_t info_flags;
  uint16_t deprecated[2];
  uint16_t width;
  uint16_t height;
  uint8_t data[]; // Pixel data followed by an optional palette
} BitmapData;
