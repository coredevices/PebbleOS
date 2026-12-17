/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/drivers/flash.h>
#include <pbl/kernel/malloc.h>

#include <pebble/services/get_bytes/get_bytes_storage.h>

bool gb_storage_flash_setup(GetBytesStorage *storage, GetBytesObjectType object_type,
                            GetBytesStorageInfo *info) {
  if (!info->flash_len ||
      (info->flash_start_addr + info->flash_len) > pbl_flash_get_geometry(FLASH)->size) {
    return false;
  }
  storage->impl_data = pbl_zalloc_check(sizeof(*info));
  memcpy(storage->impl_data, info, sizeof(*info));

  return true;
}

GetBytesInfoErrorCode gb_storage_flash_get_size(GetBytesStorage *storage, uint32_t *size) {
  *size = ((GetBytesStorageInfo *)storage->impl_data)->flash_len;
  return GET_BYTES_OK;
}

bool gb_storage_flash_read_next_chunk(GetBytesStorage *storage, uint8_t *buffer, uint32_t len) {
  uint32_t start_offset = ((GetBytesStorageInfo *)storage->impl_data)->flash_start_addr;
  if (pbl_flash_read(FLASH, storage->current_offset + start_offset, buffer, len) != 0) {
    return false;
  }
  storage->current_offset += len;
  return true;
}

void gb_storage_flash_cleanup(GetBytesStorage *storage, bool successful) {
  pbl_free(storage->impl_data);
}
