/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/ui/animation.h>
#include <pebble/applib/ui/layer.h>

typedef struct {
  Layer layer;
  int level;
  GColor bg_color;
  GColor fg_color;
  // used internally
  int16_t crumbs_x_increment;
} CrumbsLayer;

void crumbs_layer_init(CrumbsLayer *crumbs_layer, const GRect *frame, GColor bg_color,
                       GColor fg_color);

CrumbsLayer *crumbs_layer_create(GRect frame, GColor bg_color, GColor fg_color);

void crumbs_layer_set_level(CrumbsLayer *crumbs_layer, int level);

void crumbs_layer_set_colors(CrumbsLayer *crumbs_layer, GColor bg_color, GColor fg_color);

void crumbs_layer_deinit(CrumbsLayer *crumbs_layer);

void crumbs_layer_destroy(CrumbsLayer *crumbs_layer);

Animation *crumbs_layer_get_animation(CrumbsLayer *crumbs_layer);

int crumbs_layer_width(void);
