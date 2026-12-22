/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

// clang-format off

// Without the defines of the platform the header would quietly be that of a
// platform that has nothing. Only a flexible binary is built for both shapes
// or colour depths.
#if (defined(PBL_COLOR) + defined(PBL_BW) + defined(PBL_ANY_COLOR)) != 1 || \
    (defined(PBL_RECT) + defined(PBL_ROUND) + defined(PBL_ANY_SHAPE)) != 1 || \
    ((defined(PBL_ANY_SHAPE) || defined(PBL_ANY_COLOR)) && !defined(PBL_FLEXIBLE))
#error "Build with the defines of the platform, see its platform.json"
#endif

#include "pebble_fonts.h"
#include "message_keys.auto.h"
#include "src/resource_ids.auto.h"

#define PBL_APP_INFO(...) _Pragma("message \"\n\n \
  *** PBL_APP_INFO has been replaced with appinfo.json\n \
  Try updating your project with `pebble convert-project`\n \
  Visit our developer guides to learn more about appinfo.json:\n \
  http://developer.getpebble.com/guides/pebble-apps/\n \""); \
  _Pragma("GCC error \"PBL_APP_INFO has been replaced with appinfo.json\"");

#define PBL_APP_INFO_SIMPLE PBL_APP_INFO

#if defined(PBL_MODDABLE)
#include "xsffi.h"
#endif

#include <locale.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <time.h>
// The SDK build defines time_t, and hides the C library's <time.h>.
#include <sys/types.h>

// The firmware ABI fixes the width of time_t. Fail the app build, also as
// C99, if it has another one, such as the C library's.
//! @internal
typedef char pbl_time_t_size_check_app[(sizeof(time_t) == 8) ? 1 : -1];

#include "pebble_warn_unsupported_functions.h"
#include "pebble_sdk_version.h"

#ifndef __FILE_NAME__
#define __FILE_NAME__ __FILE__
#endif

// The declarations only the SDK states, in the headers of each area.
#define PBL_SDK_HEADERS

#include <pebble/api/base.h>
#include <pebble/api/clicks.h>
#include <pebble/api/internationalization.h>
#include <pebble/api/watch_info.h>
#include <pebble/api/math.h>
#include <pebble/api/wall_time.h>
#include <pebble/api/platform.h>
#include <pebble/api/alarm_service.h>
#include <pebble/api/connection_service.h>
#include <pebble/api/app_focus_service.h>
#include <pebble/api/battery_state_service.h>
#include <pebble/api/dark_mode_service.h>
#include <pebble/api/backlight_service.h>
#include <pebble/api/notification_service.h>
#include <pebble/api/pressure_service.h>
#include <pebble/api/accelerometer_service.h>
#include <pebble/api/compass_service.h>
#include <pebble/api/tick_timer_service.h>
#include <pebble/api/touch_service.h>
#include <pebble/api/health_service.h>
#include <pebble/api/data_logging.h>
#include <pebble/api/uuid.h>
#include <pebble/api/logging.h>
#include <pebble/api/dictionary.h>
#include <pebble/api/dictation.h>
#include <pebble/api/app_message.h>
#include <pebble/api/app_sync.h>
#include <pebble/api/resources.h>
#include <pebble/api/app.h>
#include <pebble/api/alloy.h>
#include <pebble/api/app_worker.h>
#include <pebble/api/app_comm.h>
#include <pebble/api/timer.h>
#include <pebble/api/memory_management.h>
#include <pebble/api/storage.h>
#include <pebble/api/wakeup.h>
#include <pebble/api/launch_reason.h>
#include <pebble/api/exit_reason.h>
#include <pebble/api/app_glance.h>
#include <pebble/api/graphics_types.h>
#include <pebble/api/graphics_context.h>
#include <pebble/api/drawing.h>
#include <pebble/api/draw_command.h>
#include <pebble/api/path_drawing.h>
#include <pebble/api/fonts.h>
#include <pebble/api/text_drawing.h>
#include <pebble/api/smartstrap.h>
#include <pebble/api/layer.h>
#include <pebble/api/recognizer.h>
#include <pebble/api/window.h>
#include <pebble/api/window_stack.h>
#include <pebble/api/animation.h>
#include <pebble/api/unobstructed_area.h>
#include <pebble/api/text_layer.h>
#include <pebble/api/scroll_layer.h>
#include <pebble/api/menu_layer.h>
#include <pebble/api/simple_menu_layer.h>
#include <pebble/api/action_bar_layer.h>
#include <pebble/api/status_bar_layer.h>
#include <pebble/api/bitmap_layer.h>
#include <pebble/api/rot_bitmap_layer.h>
#include <pebble/api/number_window.h>
#include <pebble/api/action_menu.h>
#include <pebble/api/vibes.h>
#include <pebble/api/speaker.h>
#include <pebble/api/microphone.h>
#include <pebble/api/light.h>
#include <pebble/api/preferences.h>
#include <pebble/api/standard_time.h>

// A binary built for both shapes or both colour depths is given the define of
// neither, so code that goes by one in the preprocessor is that of no
// display: it compiles, and draws for the wrong one. The compiler refuses
// the define from here on, and shows this line with what to do instead.
#if defined(PBL_ANY_SHAPE)
#pragma GCC poison PBL_ROUND PBL_RECT  // One binary for both shapes: use PBL_IF_ROUND_ELSE() or platform_display_is_round(), or narrow targetPlatforms down to "rect" or "round"
#endif
#if defined(PBL_ANY_COLOR)
#pragma GCC poison PBL_COLOR PBL_BW  // One binary for both colour depths: use PBL_IF_COLOR_ELSE(), COLOR_FALLBACK() or platform_display_is_color(), or narrow targetPlatforms down to "color" or "bw"
#endif

// clang-format on
