/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/compiler.h>

#include <pebble/applib/app_malloc.h>

PBL_WEAK void *app_malloc(size_t bytes) {
  return malloc(bytes);
}

PBL_WEAK void *app_malloc_check(size_t bytes) {
  return malloc(bytes);
}

PBL_WEAK void *app_zalloc(size_t bytes) {
  void *ptr = app_malloc(bytes);
  memset(ptr, 0, bytes);
  return ptr;
}

PBL_WEAK void *app_zalloc_check(size_t bytes) {
  return app_zalloc(bytes);
}

PBL_WEAK void *app_calloc(size_t count, size_t size) {
  return calloc(count, size);
}

PBL_WEAK void *app_calloc_check(size_t count, size_t size) {
  return app_calloc(count, size);
}

PBL_WEAK void app_free(void *ptr) {
  free(ptr);
}
