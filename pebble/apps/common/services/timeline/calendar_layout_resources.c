/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stddef.h>

#include <pbl/util/size.h>

#include <pebble/services/timeline/calendar_layout_resources.h>

static_assert(offsetof(CalendarIconImage, size) == offsetof(GDrawCommandImage, size), "");
static_assert(sizeof(CalendarIconImage) == offsetof(GDrawCommandImage, command_list.commands), "");
static_assert(offsetof(CalendarIconPath, fill_color) == offsetof(GDrawCommand, fill_color), "");
static_assert(offsetof(CalendarIconPath, radius) == offsetof(GDrawCommand, radius), "");
static_assert(sizeof(CalendarIconPath) == offsetof(GDrawCommand, points), "");

// The paths here result in pixel perfect icons with the current gpath filled algorithm,
// but when gpath filled is fixed to correctly match its coordinates, these MUST be updated.

CalendarStartIcon g_calendar_start_icon = {
  .image =
      {
        .version = 1,
        .size = {9, 9},
        .num_commands = 1,
      },
  .command =
      {
        .type = GDrawCommandTypePath,
        .fill_color = {.argb = GColorBlackARGB8},
        .num_points = PBL_STATIC_ARRAY_SIZE(GPoint, START_ICON_POINTS),
      },
  .points = START_ICON_POINTS,
};

CalendarEndIcon g_calendar_end_icon = {
  .image =
      {
        .version = 1,
        .size = {9, 9},
        .num_commands = 1,
      },
  .command =
      {
        .type = GDrawCommandTypePath,
        .fill_color = {.argb = GColorBlackARGB8},
        .num_points = PBL_STATIC_ARRAY_SIZE(GPoint, END_ICON_POINTS),
      },
  .points = END_ICON_POINTS,
};
