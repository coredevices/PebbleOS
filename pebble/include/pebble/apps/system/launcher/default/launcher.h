/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/graphics/gtypes.h>
#include <pebble/apps/system/launcher/default/menu_layer.h>
#include <pebble/apps/system/launcher/launcher.h>

typedef struct LauncherMenuArgs {
  bool reset_scroll;
} LauncherMenuArgs;

typedef struct LauncherDrawState {
  GRangeVertical selection_vertical_range;
  GColor selection_background_color;
} LauncherDrawState;

const LauncherDrawState *launcher_app_get_draw_state(void);
