/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/graphics/gtypes.h>

//! Frame of a QR code filling a window, leaving bottom_margin below it on rectangular displays.
static inline GRect prf_qr_code_frame(GRect bounds, int16_t bottom_margin) {
#if PBL_ROUND
  const int16_t size = (bounds.size.w * 10) / 14;
  return GRect((bounds.size.w - size) / 2, (bounds.size.h - size) / 2, size, size);
#else
  return GRect(10, 10, bounds.size.w - 20, bounds.size.h - 10 - bottom_margin);
#endif
}
