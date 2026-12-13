/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <applib/applib_malloc.auto.h>
#include <pebble/applib/applib_resource_private.h>
#include <pebble/graphics/draw/alloc.h>

void *graphics_malloc(size_t size) {
  return applib_malloc(size);
}

void *graphics_zalloc(size_t size) {
  return applib_zalloc(size);
}

void graphics_free(void *ptr) {
  applib_resource_munmap_or_free(ptr);
}
