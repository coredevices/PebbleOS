/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/ui/metrics.h
//! Sizes and fonts of the toolkit's widgets, which the application provides.

#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct UIMetrics {
  int16_t action_bar_width;
  int16_t action_bar_vertical_icon_margin;
  int16_t action_bar_press_animation_offset;

  int16_t status_bar_height;
  int16_t status_bar_large_bold_height;
  int16_t status_bar_extra_large_bold_height;
  int16_t status_bar_huge_height;
  //! Vertical offset of the large clocks
  int16_t status_bar_large_clock_y_offset;
  //! Whether the status bar is drawn for a round display
  bool status_bar_round;

  const char *status_bar_font_key;
  const char *status_bar_bold_font_key;
  const char *status_bar_large_bold_font_key;
  const char *status_bar_extra_large_bold_font_key;
  const char *status_bar_huge_font_key;
} UIMetrics;

//! The metrics of the display the running app was built for.
const UIMetrics *ui_metrics_get_app(void);

//! The metrics of the device's display, for the application's own windows.
const UIMetrics *ui_metrics_get_system(void);
