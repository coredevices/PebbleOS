/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once
#include <pbl/util/testing.h>

#include <pebble/applib/graphics/gtypes.h>

// For arc/radial fill algorithms
#define QUADRANTS_NUM  4 // Just in case of fluctuation
#define QUADRANT_ANGLE (TRIG_MAX_ANGLE / QUADRANTS_NUM)

typedef struct {
  int32_t angle;
  GCornerMask quadrant;
} EllipsisPartDrawConfig;

typedef struct {
  EllipsisPartDrawConfig start_quadrant;
  GCornerMask full_quadrants;
  EllipsisPartDrawConfig end_quadrant;
} EllipsisDrawConfig;

PBL_T_STATIC EllipsisDrawConfig prv_calc_draw_config_ellipsis(int32_t angle_start,
                                                              int32_t angle_end);

void prv_fill_oval_quadrant(GContext *ctx, GPoint point, uint16_t outer_radius_x,
                            uint16_t outer_radius_y, uint16_t inner_radius_x,
                            uint16_t inner_radius_y, GCornerMask quadrant);
