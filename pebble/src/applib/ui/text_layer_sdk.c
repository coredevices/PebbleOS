/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>

#include <pebble/applib/ui/text_layer.h>
#include <pebble/process_state/app_state/app_state.h>

GSize app_text_layer_get_content_size(TextLayer *text_layer) {
  PBL_ASSERTN(text_layer);
  GContext *ctx = app_state_get_graphics_context();
  return text_layer_get_content_size(ctx, text_layer);
}
