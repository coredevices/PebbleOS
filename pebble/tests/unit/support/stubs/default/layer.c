/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/ui/layer.h>

PBL_WEAK void layer_init(Layer *layer, const GRect *frame) {
}

PBL_WEAK void layer_deinit(Layer *layer) {
}

PBL_WEAK void layer_add_child(Layer *parent, Layer *child) {
}

PBL_WEAK void layer_mark_dirty(Layer *layer) {
}

PBL_WEAK void layer_set_update_proc(Layer *layer, LayerUpdateProc update_proc) {
}

PBL_WEAK bool layer_is_status_bar_layer(Layer *layer) {
  return false;
}

PBL_WEAK void layer_set_hidden(Layer *layer, bool hidden) {
}

PBL_WEAK bool layer_get_hidden(const Layer *layer) {
  return false;
}
