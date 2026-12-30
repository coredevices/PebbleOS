/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/applib_resource_private.h>
#include <pebble/graphics/draw/alloc.h>

PBL_WEAK void *graphics_malloc(size_t size) {
  return applib_malloc(size);
}

PBL_WEAK void *graphics_zalloc(size_t size) {
  return applib_zalloc(size);
}

PBL_WEAK void graphics_free(void *ptr) {
  applib_resource_munmap_or_free(ptr);
}
