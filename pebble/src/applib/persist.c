/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/kernel/syscall.h>
#include <pbl/settings/settings.h>
#include <pbl/util/math.h>

#include <pebble/applib/persist.h>
#include <pebble/applib/status.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/services/persist.h>
#include <pebble/syscall/syscall.h>

static_assert(PERSIST_DATA_MAX_LENGTH <= PBL_SETTINGS_VAL_MAX_LEN,
              "PERSIST_DATA_MAX_LENGTH is larger than the max length that "
              "settings_file supports.");

PBL_SYSCALL(size_t, persist_get_max_size) {
  return persist_service_get_max_size();
}

PBL_SYSCALL(bool, persist_exists, (VAL, const uint32_t, key)) {
  return persist_service_exists(&sys_process_manager_get_current_process_md()->uuid, key);
}

PBL_SYSCALL(int, persist_get_size, (VAL, const uint32_t, key)) {
  int ret = persist_service_get_len(&sys_process_manager_get_current_process_md()->uuid, key);
  return (ret < 0) ? status_from_errno(ret) : ret;
}

PBL_SYSCALL(bool, persist_read_bool, (VAL, const uint32_t, key)) {
  bool value = false;
  persist_service_get(&sys_process_manager_get_current_process_md()->uuid, key, &value,
                      sizeof(value));
  return value;
}

PBL_SYSCALL(int32_t, persist_read_int, (VAL, const uint32_t, key)) {
  int32_t value = 0;
  persist_service_get(&sys_process_manager_get_current_process_md()->uuid, key, &value,
                      sizeof(value));
  return value;
}

PBL_SYSCALL(int, persist_read_data, (VAL, const uint32_t, key),
            (OUT_BUF, void *, buffer, buffer_size), (VAL, const size_t, buffer_size)) {
  int ret = persist_service_read(&sys_process_manager_get_current_process_md()->uuid, key, buffer,
                                 buffer_size);
  if (ret == -EINVAL) {
    return E_INTERNAL;
  }
  return (ret < 0) ? status_from_errno(ret) : ret;
}

// Legacy version to prevent previous app breakage, __deprecated preserves order
int persist_read_data__deprecated(const uint32_t key, const size_t buffer_size, void *buffer) {
  return persist_read_data(key, buffer, buffer_size);
}

int persist_read_string(const uint32_t key, char *buffer, const size_t buffer_size) {
  const int read_result = persist_read_data(key, buffer, buffer_size);
  if (read_result >= 0) {
    buffer[read_result - 1] = '\0';
  }
  return read_result;
}

// Legacy version to prevent previous app breakage, __deprecated preserves order
int persist_read_string__deprecated(const uint32_t key, const size_t buffer_size, char *buffer) {
  return persist_read_string(key, buffer, buffer_size);
}

PBL_SYSCALL(status_t, persist_write_bool, (VAL, const uint32_t, key), (VAL, const bool, value)) {
  int ret = persist_service_set(&sys_process_manager_get_current_process_md()->uuid, key, &value,
                                sizeof(value));
  return (ret < 0) ? status_from_errno(ret) : (status_t)sizeof(value);
}

PBL_SYSCALL(status_t, persist_write_int, (VAL, const uint32_t, key), (VAL, const int32_t, value)) {
  int ret = persist_service_set(&sys_process_manager_get_current_process_md()->uuid, key, &value,
                                sizeof(value));
  return (ret < 0) ? status_from_errno(ret) : (status_t)sizeof(value);
}

PBL_SYSCALL(int, persist_write_data, (VAL, const uint32_t, key),
            (IN_BUF, const void *, buffer, buffer_size), (VAL, const size_t, buffer_size)) {
  const size_t size = PBL_MIN(buffer_size, PERSIST_DATA_MAX_LENGTH);
  int ret =
      persist_service_set(&sys_process_manager_get_current_process_md()->uuid, key, buffer, size);
  return (ret < 0) ? status_from_errno(ret) : (int)size;
}

// Legacy version to prevent previous app breakage, __deprecated preserves order
int persist_write_data__deprecated(const uint32_t key, const size_t buffer_size,
                                   const void *buffer) {
  return persist_write_data(key, buffer, buffer_size);
}

PBL_SYSCALL(int, persist_write_string, (VAL, const uint32_t, key), (STR, const char *, cstring)) {
  const size_t size = PBL_MIN(strlen(cstring) + 1, PERSIST_DATA_MAX_LENGTH);
  int ret =
      persist_service_set(&sys_process_manager_get_current_process_md()->uuid, key, cstring, size);
  return (ret < 0) ? status_from_errno(ret) : (int)size;
}

PBL_SYSCALL(status_t, persist_delete, (VAL, const uint32_t, key)) {
  int ret = persist_service_delete(&sys_process_manager_get_current_process_md()->uuid, key);
  return (ret < 0) ? status_from_errno(ret) : S_TRUE;
}
