/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/bluetooth/responsiveness.h>
#include <pbl/board/partitions.h>
#include <pbl/drivers/flash.h>
#include <pbl/kernel/malloc.h>
#include <pbl/pp/session.h>
#include <pbl/util/math.h>

#include <pebble/resource/resource_storage_flash.h>
#include <pebble/services/put_bytes/put_bytes.h>
#include <pebble/services/put_bytes/put_bytes_storage_raw.h>
#include <pebble/system/firmware_storage.h>

typedef struct MemoryLayout {
  struct pbl_flash_partition part;

  //! An optional offset from the beginning of the object's section in flash. This is useful if
  //! you need to insert some derived metadata after the object has been written to flash.
  uint32_t start_offset;
} MemoryLayout;

static const MemoryLayout *prv_get_layout_for_type(PutBytesObjectType object_type) {
#ifdef CONFIG_BOOT_PBLBOOT
  static const uint32_t start_offset = 0U;
#else
  static const uint32_t start_offset = sizeof(FirmwareDescription);
#endif
  static const MemoryLayout layouts[] = {
    [ObjectFirmware - 1] = {PART_FIRMWARE_DEST, start_offset},
    [ObjectRecovery - 1] = {PART_PRF_STAGING, start_offset},
  };
  static MemoryLayout resource_layout;

  if (object_type == ObjectSysResources) {
    const SystemResourceBank *bank = resource_storage_flash_get_unused_bank();
    resource_layout = (MemoryLayout){
      .part = {.offset = bank->begin, .size = bank->end - bank->begin},
    };
    return &resource_layout;
  } else {
    return &layouts[object_type - 1];
  }
}

#ifdef CONFIG_BOOT_PBLBOOT
#define RESET_VECTOR_OFFSET (CONFIG_FIRMWARE_OFFSET + sizeof(uint32_t))
#define RESET_VECTOR_END    (RESET_VECTOR_OFFSET + sizeof(uint32_t))

// Reject a PRF sent as normal firmware before the slot can become bootable. A vector
// split across two packets, or already present on resume, starts in flash.
static bool prv_normal_vector_valid(uint32_t offset, const uint8_t *data) {
  uint32_t vector;
  const uint32_t split = PBL_CLAMP(offset, RESET_VECTOR_OFFSET, RESET_VECTOR_END);
  const uint32_t prefix = split - RESET_VECTOR_OFFSET;
  if (prefix &&
      pbl_flash_partition_read(PART_FIRMWARE_DEST, RESET_VECTOR_OFFSET, &vector, prefix) != 0) {
    return false;
  }
  if (prefix < sizeof(vector)) {
    memcpy((uint8_t *)&vector + prefix, data + (split - offset), sizeof(vector) - prefix);
  }

  const uint32_t base = CONFIG_FLASH_BASE + PART_FIRMWARE_DEST_OFFSET + CONFIG_FIRMWARE_OFFSET;
  return firmware_storage_valid_reset_vector(vector, base,
                                             PART_FIRMWARE_DEST_SIZE - CONFIG_FIRMWARE_OFFSET);
}
#endif

// A resumed PRF must not share the slot with a bootable normal firmware.
static bool prv_can_resume(PutBytesObjectType type) {
#ifndef PART_SCRATCH_OFFSET
  if (type == ObjectRecovery) {
    return pbl_flash_is_erased(FLASH, PART_FIRMWARE_DEST_OFFSET, sizeof(uint32_t));
  }
#ifdef CONFIG_BOOT_PBLBOOT
  if (type == ObjectFirmware) {
    return !pbl_flash_is_erased(FLASH, PART_FIRMWARE_DEST_OFFSET, sizeof(uint32_t));
  }
#endif
#endif
  return true;
}

bool pb_storage_raw_get_status(PutBytesObjectType obj_type, PbInstallStatus *status) {
  const MemoryLayout *layout = prv_get_layout_for_type(obj_type);

  if (!prv_can_resume(obj_type)) {
    return false;
  }

  const size_t read_buffer_size = 2048;
  uint8_t *read_buffer = pbl_zalloc(read_buffer_size);

  bool success = false;

  if (!read_buffer) {
    // If we can't alloc 2kB put bytes is likely going to fail anyway so just fallback to default
    // impl
    return success;
  }

  uint32_t curr_read_address = layout->part.offset + layout->part.size;
  uint32_t stop_read_address = layout->part.offset + layout->start_offset;

  // Walk through the bank backwards. We rely on the NOR flash property that an "erased" byte will
  // read 0xff. When we encounter a byte which is not 0xff, we have found data which has been
  // written.
  while (curr_read_address > stop_read_address) {
    size_t bytes_left = curr_read_address - stop_read_address;
    size_t bytes_to_read = PBL_MIN(bytes_left, read_buffer_size);
    curr_read_address -= bytes_to_read;

    if (pbl_flash_read(FLASH, curr_read_address, read_buffer, bytes_to_read) != 0) {
      goto cleanup;
    }
    for (int i = (bytes_to_read - 1); i >= 0; i--) {
      if (read_buffer[i] != 0xff) {
        uint32_t data_at = curr_read_address + i;

        // FIXME: To get bytes_written we should really be adding + 1. However, for FW installs,
        // PBs expects that a resource pack and firmware has been transmitted. To guarantee this
        // happens, never tell the mobile app that all bytes have been transferred. I don't see a
        // great way of resolving this that doesn't result in messing around with the PB state
        // machine which I'd like to avoid if this gets pulled into silk PRF
        uint32_t bytes_written = data_at - stop_read_address;
        if (bytes_written == 0) {
          goto cleanup;
        }

        // TODO: We are perpetuating the defective crc here. Maybe this is as good an excuse as any
        // for the mobile apps to implement flash_crc32
        uint32_t crc;
        if (pbl_flash_crc32_legacy(FLASH, stop_read_address, bytes_written, &crc) != 0) {
          goto cleanup;
        }

        *status = (PbInstallStatus){.num_bytes_written = bytes_written, .crc_of_bytes = crc};

        success = true;
        goto cleanup;
      }
    }
  }

cleanup:
  pbl_free(read_buffer);
  return success;
}

bool pb_storage_raw_init(PutBytesStorage *storage, PutBytesObjectType object_type,
                         uint32_t total_size, PutBytesStorageInfo *info, uint32_t append_offset) {
  const MemoryLayout *layout = prv_get_layout_for_type(object_type);
  const uint32_t max_size = layout->part.size - layout->start_offset;
  if (!total_size || append_offset > max_size || total_size > max_size - append_offset ||
      (append_offset && !prv_can_resume(object_type))) {
    return false;
  }

#ifdef CONFIG_BOOT_PBLBOOT
  if (object_type == ObjectFirmware && append_offset >= RESET_VECTOR_END &&
      !prv_normal_vector_valid(append_offset, nullptr)) {
    return false;
  }
#endif

  storage->impl_data = (void *)layout;

  storage->current_offset = layout->start_offset;

  if (append_offset == 0) {
    // Reduce BLE activity while the blocking erase runs, to lower stack pressure on the
    // NimbleHost task. Scoped to the erase only: this is the request chunk streaming holds at
    // PBL_BT_RESPONSE_TIME_MIN. A period of zero ends it now; taking it back would hold it for
    // longer than the erase blocks what lets go of it.
    put_bytes_set_response_time(PBL_BT_RESPONSE_TIME_MIN, 0);

    // Erase the entire destination for resume detection, including the old slot header
    // when staging a PRF at the end of a firmware slot.
    const struct pbl_flash_partition dest =
        object_type == ObjectRecovery ? PART_FIRMWARE_DEST : layout->part;
    int ret = pbl_flash_partition_erase(dest, 0, dest.size);

    // Restore the fast interval so the init ACK isn't delayed by the slow connection parameters.
    put_bytes_set_response_time(PBL_BT_RESPONSE_TIME_MIN, PUT_BYTES_FAST_LINK_TIMEOUT_S);

    if (ret != 0) {
      return false;
    }
  } else {
    // Some data we want has already been written, just continue from last valid location!
    storage->current_offset += append_offset;
  }

  return true;
}

uint32_t pb_storage_raw_get_max_size(PutBytesObjectType object_type) {
  const MemoryLayout *layout = prv_get_layout_for_type(object_type);
  return layout->part.size - layout->start_offset;
}

int pb_storage_raw_write(PutBytesStorage *storage, uint32_t offset, const uint8_t *buffer,
                         uint32_t length) {
  const MemoryLayout *layout = storage->impl_data;

#ifdef CONFIG_BOOT_PBLBOOT
  if (layout->part.offset == PART_FIRMWARE_DEST_OFFSET && offset < RESET_VECTOR_END &&
      length >= RESET_VECTOR_END - offset && !prv_normal_vector_valid(offset, buffer)) {
    return -EINVAL;
  }
#endif

  return pbl_flash_partition_write(layout->part, offset, buffer, length);
}

int pb_storage_raw_calculate_crc(PutBytesStorage *storage, PutBytesCrcType crc_type,
                                 uint32_t *crc) {
  const MemoryLayout *layout = storage->impl_data;

  const unsigned int start_address = layout->part.offset + layout->start_offset;
  const unsigned int length = storage->current_offset - layout->start_offset;
  if (crc_type == PutBytesCrcType_Legacy) {
    return pbl_flash_crc32_legacy(FLASH, start_address, length, crc);
  }

  return pbl_flash_crc32(FLASH, start_address, length, crc);
}

void pb_storage_raw_deinit(PutBytesStorage *storage, bool is_success) {
  // Restore normal BLE responsiveness that was reduced in pb_storage_raw_init
  put_bytes_set_response_time(PBL_BT_RESPONSE_TIME_MIN, PUT_BYTES_FAST_LINK_TIMEOUT_S);
}
