/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/applib/ui/status_bar_layer.h>
#include <pebble/graphics/ui/status_bar_layer.h>

PBL_WEAK void status_bar_layer_render(GContext *ctx, const GRect *bounds,
                                      StatusBarLayerConfig *config) {
}

PBL_WEAK void status_bar_layer_init(StatusBarLayer *status_bar_layer) {
}

PBL_WEAK void status_bar_layer_set_colors(StatusBarLayer *status_bar_layer, GColor background,
                                          GColor foreground) {
}

PBL_WEAK void status_bar_layer_set_colors_follow_theme(StatusBarLayer *status_bar_layer,
                                                       bool transparent_background) {
}

PBL_WEAK void status_bar_layer_deinit(StatusBarLayer *status_bar_layer) {
}

PBL_WEAK void status_bar_layer_set_separator_mode(StatusBarLayer *status_bar_layer,
                                                  StatusBarLayerSeparatorMode mode) {
}

PBL_WEAK int16_t status_bar_layer_get_height_for_mode(StatusBarLayerMode mode) {
  return STATUS_BAR_LAYER_HEIGHT;
}
