/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/draw/alloc.h>
#include <pebble/graphics/ui/alloc.h>

PBL_WEAK size_t ui_object_size(UIObject object, size_t size) {
  return size;
}

PBL_WEAK void *ui_object_malloc(UIObject object, size_t size) {
  return graphics_malloc(ui_object_size(object, size));
}

PBL_WEAK void *ui_object_zalloc(UIObject object, size_t size) {
  return graphics_zalloc(ui_object_size(object, size));
}
