/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/timeline/calendar_layout.h>

LayoutLayer *PBL_WEAK calendar_layout_create(const LayoutLayerConfig *config) {
  return nullptr;
}

bool PBL_WEAK calendar_layout_verify(bool existing_attributes[]) {
  return false;
}
