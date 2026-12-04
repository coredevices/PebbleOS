/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/drivers/display/driver.h>
#include <pbl/util/math.h>

void pbl_display_round_mask_circle(uint8_t *mask, uint16_t width, uint16_t height) {
  const int64_t w = width;
  const int64_t h = height;

  for (uint16_t y = 0U; y < height / 2U; y++) {
    // From the middle to the row's center, in half pixels
    const int64_t dy = h - 1 - (2 * (int64_t)y);
    // Width of the circle at the row's center, times h
    const int64_t chord = integer_sqrt(((h * h) - (dy * dy)) * w * w);
    // Pixels x whose centers are outside: 2x + 1 < w - chord / h
    const int64_t outside = ((w - 1) * h) - chord;

    mask[y] = (outside > 0) ? (uint8_t)((outside + (2 * h) - 1) / (2 * h)) : 0U;
  }
}
