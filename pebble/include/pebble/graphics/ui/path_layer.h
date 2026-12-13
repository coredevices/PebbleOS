/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/graphics/draw/gpath.h>
#include <pebble/graphics/ui/layer.h>

typedef struct PathLayer {
  Layer layer;
  GPath path;
  GColor stroke_color;
  GColor fill_color;
} PathLayer;

void path_layer_init(PathLayer *path_layer, const GPathInfo *path_info);

void path_layer_set_stroke_color(PathLayer *path_layer, GColor color);

void path_layer_set_fill_color(PathLayer *path_layer, GColor color);
