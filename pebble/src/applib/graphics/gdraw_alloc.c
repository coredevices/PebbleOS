/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <applib/applib_malloc.auto.h>
#include <pebble/applib/applib_resource_private.h>
#include <pebble/gdraw/alloc.h>

void *gdraw_malloc(size_t size) {
  return applib_malloc(size);
}

void *gdraw_zalloc(size_t size) {
  return applib_zalloc(size);
}

void gdraw_free(void *ptr) {
  applib_resource_munmap_or_free(ptr);
}
