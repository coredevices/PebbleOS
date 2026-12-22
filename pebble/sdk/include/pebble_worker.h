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
typedef char pbl_time_t_size_check_worker[(sizeof(time_t) == 8) ? 1 : -1];

#include "pebble_warn_unsupported_functions.h"
#include "pebble_worker_sdk_version.h"

#ifndef __FILE_NAME__
#define __FILE_NAME__ __FILE__
#endif

// The declarations only the SDK states, in the headers of each area.
#define PBL_SDK_HEADERS

#include <pebble/api/base.h>
#include <pebble/api/watch_info.h>
#include <pebble/api/math.h>
#include <pebble/api/wall_time.h>
#include <pebble/api/platform.h>
#include <pebble/api/alarm_service.h>
#include <pebble/api/connection_service.h>
#include <pebble/api/battery_state_service.h>
#include <pebble/api/pressure_service.h>
#include <pebble/api/accelerometer_service.h>
#include <pebble/api/compass_service.h>
#include <pebble/api/tick_timer_service.h>
#include <pebble/api/health_service.h>
#include <pebble/api/data_logging.h>
#include <pebble/api/uuid.h>
#include <pebble/api/logging.h>
#include <pebble/api/dictionary.h>
#include <pebble/api/worker.h>
#include <pebble/api/app_worker.h>
#include <pebble/api/timer.h>
#include <pebble/api/memory_management.h>
#include <pebble/api/storage.h>
#include <pebble/api/standard_time.h>

// A binary built for both shapes or both colour depths is given the define of
// neither, so code that goes by one in the preprocessor is that of no
// display: it compiles, and draws for the wrong one. The compiler refuses
// the define from here on, and shows this line with what to do instead.
#if defined(PBL_ANY_SHAPE)
#pragma GCC poison PBL_ROUND PBL_RECT  // One binary for both shapes: use platform_display_is_round(), or narrow targetPlatforms down to "rect" or "round"
#endif
#if defined(PBL_ANY_COLOR)
#pragma GCC poison PBL_COLOR PBL_BW  // One binary for both colour depths: use platform_display_is_color(), or narrow targetPlatforms down to "color" or "bw"
#endif

// clang-format on
