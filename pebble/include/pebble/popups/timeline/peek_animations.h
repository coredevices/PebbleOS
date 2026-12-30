/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/graphics/gtypes.h>

#define PEEK_ANIMATIONS_SPEED_LINES_OFFSET_X (7)
//! Horizontal center of the timeline speed lines, relative to their draw offset: 8 lines of 2 px
//! every 12 px, the first starting 2 px left of the offset
#define PEEK_ANIMATIONS_TIMELINE_SPEED_LINES_CENTER_X (41)

void peek_animations_draw_compositor_foreground_speed_lines(GContext *ctx, GPoint offset);

void peek_animations_draw_compositor_background_speed_lines(GContext *ctx, GPoint offset);

void peek_animations_draw_timeline_speed_lines(GContext *ctx, GPoint offset);
