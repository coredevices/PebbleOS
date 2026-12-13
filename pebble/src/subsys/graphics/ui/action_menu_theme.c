/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "action_menu_theme.h"

#include <pebble/applib/dark_mode_service.h>
#include <pebble/graphics/display.h>
#include <pebble/shell/system_theme.h>

bool action_menu_theme__is_dark_mode(void) {
  // system_theme_is_dark_mode() only answers for system UI, so third-party apps query the
  // global setting through the dark mode service instead.
  return system_theme_is_system_ui() ? system_theme_is_dark_mode() : dark_mode_service_peek();
}

GColor action_menu_theme__background_color(void) {
  return action_menu_theme__is_dark_mode() ? GColorBlack : GColorWhite;
}

GColor action_menu_theme__foreground_color(void) {
  // Mute unselected text only in dark mode: dark gray on white is hard to read on
  // reflective displays, so light mode relies on the bold selected font instead.
  if (!action_menu_theme__is_dark_mode()) {
    return GColorBlack;
  }
  return GRAPHICS_IF_COLOR_ELSE(GColorLightGray, GColorWhite);
}

GColor action_menu_theme__highlight_background_color(void) {
  // The focused item is distinguished by its bold text and foreground color. Invert the
  // theme on black and white displays so the selection stays visible.
  return GRAPHICS_IF_COLOR_ELSE(action_menu_theme__background_color(),
                                action_menu_theme__is_dark_mode() ? GColorWhite : GColorBlack);
}

GColor action_menu_theme__highlight_foreground_color(void) {
  return gcolor_legible_over(action_menu_theme__highlight_background_color());
}

GColor action_menu_theme__short_highlight_background_color(void) {
  // Color emoji ignore the text color, so short and glyph grids need a tile behind the
  // selection. Keep it neutral and theme-derived.
  return GRAPHICS_IF_COLOR_ELSE(
      action_menu_theme__is_dark_mode() ? GColorDarkGray : GColorLightGray,
      action_menu_theme__is_dark_mode() ? GColorWhite : GColorBlack);
}

GColor action_menu_theme__short_highlight_foreground_color(void) {
  return gcolor_legible_over(action_menu_theme__short_highlight_background_color());
}
