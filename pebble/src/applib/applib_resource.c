/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <applib/applib_malloc.auto.h>
#include <pebble/applib/applib_resource_private.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/resource/resource_storage_builtin.h>
#include <pebble/resource/resource_storage_flash.h>
#include <pebble/syscall/syscall.h>

ResHandle applib_resource_get_handle(uint32_t resource_id) {
  if (sys_resource_is_valid(sys_get_current_resource_num(), resource_id)) {
    return (ResHandle)(uintptr_t)resource_id;
  }

  return 0;
}

size_t applib_resource_size(ResHandle h) {
  return sys_resource_size(sys_get_current_resource_num(), (uint32_t)(uintptr_t)h);
}

size_t applib_resource_load(ResHandle h, uint8_t *buffer, size_t max_length) {
  return sys_resource_load_range(sys_get_current_resource_num(), (uint32_t)(uintptr_t)h, 0, buffer,
                                 max_length);
}

size_t applib_resource_load_byte_range(ResHandle h, uint32_t start_offset, uint8_t *buffer,
                                       size_t num_bytes) {
  return sys_resource_load_range(sys_get_current_resource_num(), (uint32_t)(uintptr_t)h,
                                 start_offset, buffer, num_bytes);
}

static void *prv_mmap_or_load(ResAppNum app_num, uint32_t resource_id, size_t offset,
                              size_t num_bytes, bool used_aligned, bool may_fail) {
  if (num_bytes == 0) {
    return nullptr;
  }

  const uint8_t *mapped_data = (app_num == SYSTEM_APP)
                                   ? sys_resource_read_only_bytes(SYSTEM_APP, resource_id, nullptr)
                                   : nullptr;

  uint8_t *result = nullptr;

  if (mapped_data) {
    applib_resource_track_mmapped(mapped_data);
    result = (uint8_t *)(mapped_data + offset);
  } else {
    // Over-allocate by 7 bytes so that clients of this API can align the data
    const size_t size = num_bytes + (used_aligned ? 7 : 0);
    result = may_fail ? applib_malloc_try(size) : applib_malloc(size);
    if (!result ||
        sys_resource_load_range(app_num, resource_id, offset, result, num_bytes) != num_bytes) {
      applib_free(result);
      return nullptr;
    }
  }

  return result;
}

void *applib_resource_mmap_or_load(ResAppNum app_num, uint32_t resource_id, size_t offset,
                                   size_t num_bytes, bool used_aligned) {
  return prv_mmap_or_load(app_num, resource_id, offset, num_bytes, used_aligned, false);
}

void *applib_resource_mmap_or_load_try(ResAppNum app_num, uint32_t resource_id, size_t offset,
                                       size_t num_bytes, bool used_aligned) {
  return prv_mmap_or_load(app_num, resource_id, offset, num_bytes, used_aligned, true);
}

void applib_resource_munmap_or_free(void *bytes) {
  if (!applib_resource_munmap(bytes)) {
    applib_free(bytes);
  }
}

// Mmapped resources are direct pointers into never-freed flash: nothing to
// refcount or release, callers must just not free() them.
static bool prv_resource_is_mmapped(const void *bytes) {
  return resource_storage_builtin_bytes_are_readonly(bytes) ||
         resource_storage_flash_bytes_are_readonly(bytes);
}

bool applib_resource_track_mmapped(const void *bytes) {
  return prv_resource_is_mmapped(bytes);
}

bool applib_resource_is_mmapped(const void *bytes) {
  return prv_resource_is_mmapped(bytes);
}

bool applib_resource_munmap(const void *bytes) {
  return prv_resource_is_mmapped(bytes);
}