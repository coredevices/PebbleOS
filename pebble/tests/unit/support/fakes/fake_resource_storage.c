/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>
#include <stdio.h>

#include <pbl/board/partitions.h>
#include <pbl/util/string.h>

#include <pebble/resource/resource.h>
#include <pebble/resource/resource_storage_flash.h>
#include <pebble/resource/resource_storage_impl.h>

void resource_storage_get_file_name(char *name, size_t buf_length, ResAppNum resource_bank) {
  concat_str_int("res_bank", resource_bank, name, buf_length);
}

void resource_storage_clear(ResAppNum app_num) {
  return;
}

const SystemResourceBank *resource_storage_flash_get_unused_bank(void) {
  static const SystemResourceBank unused_bank = {
    .begin = PART_SYSTEM_RESOURCES_BANK_1_OFFSET,
    .end = PART_SYSTEM_RESOURCES_BANK_1_OFFSET + PART_SYSTEM_RESOURCES_BANK_1_SIZE,
  };
  return &unused_bank;
}
