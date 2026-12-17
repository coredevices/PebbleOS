/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/size.h>

#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/platform.h>
#include <pebble/applib/ui/action_bar_layer.h>
#include <pebble/applib/ui/status_bar_layer.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/graphics/ui/metrics.h>
#include <pebble/process_management/process_manager.h>

#ifdef CONFIG_SYSTEM_RESOURCES_PACK
#define HUGE_FONT_KEY(huge, extra_large_bold) (huge)
#else
// Only the pack has Gothic 36 Bold
#define HUGE_FONT_KEY(huge, extra_large_bold) (extra_large_bold)
#endif

#define STATUS_BAR_FONTS                                                                          \
  .status_bar_font_key = FONT_KEY_GOTHIC_14, .status_bar_bold_font_key = FONT_KEY_GOTHIC_14_BOLD, \
  .status_bar_large_bold_font_key = FONT_KEY_GOTHIC_18_BOLD,                                      \
  .status_bar_extra_large_bold_font_key = FONT_KEY_GOTHIC_24_BOLD,                                \
  .status_bar_huge_font_key = HUGE_FONT_KEY(FONT_KEY_GOTHIC_28_BOLD, FONT_KEY_GOTHIC_24_BOLD)

#define STATUS_BAR_FONTS_LARGE                                                                    \
  .status_bar_font_key = FONT_KEY_GOTHIC_18, .status_bar_bold_font_key = FONT_KEY_GOTHIC_18_BOLD, \
  .status_bar_large_bold_font_key = FONT_KEY_GOTHIC_24_BOLD,                                      \
  .status_bar_extra_large_bold_font_key = FONT_KEY_GOTHIC_28_BOLD,                                \
  .status_bar_huge_font_key = HUGE_FONT_KEY(FONT_KEY_GOTHIC_36_BOLD, FONT_KEY_GOTHIC_28_BOLD)

#define METRICS(plat, ...)                                                                 \
  [plat] = {                                                                               \
    .action_bar_width = _ACTION_BAR_WIDTH(plat),                                           \
    .status_bar_height = _STATUS_BAR_LAYER_HEIGHT(plat),                                   \
    .status_bar_large_bold_height = _STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT(plat),             \
    .status_bar_extra_large_bold_height = _STATUS_BAR_LAYER_EXTRA_LARGE_BOLD_HEIGHT(plat), \
    .status_bar_huge_height = _STATUS_BAR_LAYER_HUGE_HEIGHT(plat),                         \
    __VA_ARGS__                                                                            \
  }

static const UIMetrics s_metrics[] = {
  METRICS(PlatformTypeAplite, .action_bar_vertical_icon_margin = 24,
          .action_bar_press_animation_offset = 5, STATUS_BAR_FONTS),
  METRICS(PlatformTypeBasalt, .action_bar_vertical_icon_margin = 24,
          .action_bar_press_animation_offset = 5, STATUS_BAR_FONTS),
  METRICS(PlatformTypeChalk, .action_bar_vertical_icon_margin = 53,
          .action_bar_press_animation_offset = 4, .status_bar_round = true, STATUS_BAR_FONTS),
  METRICS(PlatformTypeDiorite, .action_bar_vertical_icon_margin = 24,
          .action_bar_press_animation_offset = 5, STATUS_BAR_FONTS),
  METRICS(PlatformTypeEmery, .action_bar_vertical_icon_margin = 45,
          .action_bar_press_animation_offset = 5, STATUS_BAR_FONTS_LARGE),
  METRICS(PlatformTypeFlint, .action_bar_vertical_icon_margin = 24,
          .action_bar_press_animation_offset = 5, STATUS_BAR_FONTS),
  // The large clocks need a few more pixels to clear the curve of the display
  METRICS(PlatformTypeGabbro, .action_bar_vertical_icon_margin = 80,
          .action_bar_press_animation_offset = 4, .status_bar_round = true,
          .status_bar_large_clock_y_offset = 3, STATUS_BAR_FONTS_LARGE),
};

static const UIMetrics *prv_get(PlatformType platform) {
  if ((unsigned int)platform >= PBL_ARRAY_SIZE(s_metrics)) {
    platform = PlatformTypeAplite;
  }
  return &s_metrics[platform];
}

const UIMetrics *ui_metrics_get_app(void) {
  return prv_get(process_manager_current_platform());
}

const UIMetrics *ui_metrics_get_system(void) {
  return prv_get(PBL_PLATFORM_TYPE_CURRENT);
}
