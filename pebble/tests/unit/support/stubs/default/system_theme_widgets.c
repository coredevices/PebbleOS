/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/applib/graphics/fonts.h>
#include <pebble/shell/system_theme.h>

// As the application's, through what tests override
static const char *const s_text_layer_default_fonts[NumPreferredContentSizes] = {
  [PreferredContentSizeSmall] = FONT_KEY_GOTHIC_14_BOLD,
  [PreferredContentSizeMedium] = FONT_KEY_GOTHIC_14_BOLD,
  [PreferredContentSizeLarge] = FONT_KEY_GOTHIC_18_BOLD,
  [PreferredContentSizeExtraLarge] = FONT_KEY_GOTHIC_18_BOLD,
};

PBL_WEAK GFont system_theme_get_widget_font(UIWidgetFont font) {
  switch (font) {
    case UIWidgetFont_TextLayer:
      return fonts_get_system_font(
          s_text_layer_default_fonts[system_theme_get_default_content_size_for_runtime_platform()]);
    case UIWidgetFont_MenuCellTitle:
      return fonts_get_system_font(FONT_KEY_GOTHIC_28);
    case UIWidgetFont_MenuCellHeader:
      return fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
    case UIWidgetFont_NumberWindowLabel:
      return fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
    case UIWidgetFont_NumberWindowValue:
      return fonts_get_system_font(FONT_KEY_BITHAM_34_MEDIUM_NUMBERS);
  }
  return nullptr;
}

PBL_WEAK bool system_theme_init_widget_image(UIWidgetImage image, GBitmap *bitmap) {
  return false;
}
