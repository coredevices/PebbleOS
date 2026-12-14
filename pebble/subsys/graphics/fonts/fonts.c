/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/graphics/fonts/fonts.h>

uint8_t fonts_get_font_height(GFont font) {
  FontInfo *fontinfo = (FontInfo *)font;
  return fontinfo->max_height;
}

int16_t fonts_get_font_cap_offset(GFont font) {
  if (!font) {
    return 0;
  }

  // TODO: approximation, use the font-specific cap height
  return (int16_t)(((int16_t)font->max_height) * 22 / 100);
}
