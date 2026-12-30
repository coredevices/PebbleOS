/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "action_menu_theme.h"

#include <pebble/graphics/display.h>
#include <pebble/graphics/ui/theme.h>

bool action_menu_theme__is_dark_mode(void) {
  // system_theme_is_dark_mode() only answers for system UI, so third-party apps query the
  // global setting through the dark mode service instead.
  return system_theme_is_dark_for_process();
}

GColor action_menu_theme__background_color(void) {
  // Action menus are drawn on black in both themes.
  return GColorBlack;
}

GColor action_menu_theme__foreground_color(void) {
  // Dark gray keeps the white selected row distinct on black in both themes.
  return GRAPHICS_IF_COLOR_ELSE(GColorDarkGray, GColorWhite);
}

GColor action_menu_theme__highlight_background_color(void) {
  // Invert the selection on black and white displays so it stays visible.
  return GRAPHICS_IF_COLOR_ELSE(GColorBlack, GColorWhite);
}

GColor action_menu_theme__highlight_foreground_color(void) {
  return gcolor_legible_over(action_menu_theme__highlight_background_color());
}

GColor action_menu_theme__short_highlight_background_color(void) {
  // Color emoji ignore the text color, so short and glyph grids need a tile behind the
  // selection.
  return GRAPHICS_IF_COLOR_ELSE(GColorDarkGray, GColorWhite);
}

GColor action_menu_theme__short_highlight_foreground_color(void) {
  return gcolor_legible_over(action_menu_theme__short_highlight_background_color());
}
