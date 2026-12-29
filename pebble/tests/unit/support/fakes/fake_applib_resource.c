/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_resource_syscalls.h"

#include <pebble/applib/applib_resource_private.h>

bool applib_resource_is_mmapped(const void *bytes) {
  return false;
}

void applib_resource_munmap_or_free(void *bytes) {
  free(bytes);
}

static void *prv_load(ResAppNum app_num, uint32_t resource_id, size_t offset, size_t num_bytes,
                      bool used_aligned) {
  uint8_t *result = malloc(num_bytes + (used_aligned ? 7 : 0));
  if (!result ||
      sys_resource_load_range(app_num, resource_id, offset, result, num_bytes) != num_bytes) {
    free(result);
    return nullptr;
  }
  return result;
}

static size_t s_max_bytes = SIZE_MAX;

void fake_applib_resource_set_max_bytes(size_t max_bytes) {
  s_max_bytes = max_bytes;
}

void *applib_resource_mmap_or_load(ResAppNum app_num, uint32_t resource_id, size_t offset,
                                   size_t num_bytes, bool used_aligned) {
  // Privileged code does not survive this allocation failing
  if (num_bytes > s_max_bytes) {
    fprintf(stderr, "fatal: out of memory loading %zu bytes of resource %u\n", num_bytes,
            (unsigned int)resource_id);
    abort();
  }
  return prv_load(app_num, resource_id, offset, num_bytes, used_aligned);
}

static size_t s_try_max_bytes = SIZE_MAX;

void fake_applib_resource_set_try_max_bytes(size_t max_bytes) {
  s_try_max_bytes = max_bytes;
}

void *applib_resource_mmap_or_load_try(ResAppNum app_num, uint32_t resource_id, size_t offset,
                                       size_t num_bytes, bool used_aligned) {
  if (num_bytes > s_try_max_bytes) {
    return nullptr;
  }
  return prv_load(app_num, resource_id, offset, num_bytes, used_aligned);
}
