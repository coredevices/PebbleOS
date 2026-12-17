/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/ui/scroll_layer.h>

bool PBL_WEAK scroll_layer_is_instance(const Layer *layer) {
  return false;
}
