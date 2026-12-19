/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

//! @file firmware_storage.h
//! Utilities for reading a firmware image stored in flash.

#include <stdint.h>

#include <pbl/board/partitions.h>
#include <pbl/kernel/compiler.h>

//! Where a firmware update is written, and read back from once the transfer is over: the
//! scratch area where the board has one; otherwise, with pblboot, the slot not running, or slot 0
//! from recovery, and without it slot 1.
#ifdef PART_SCRATCH_OFFSET
#define PART_FIRMWARE_DEST_OFFSET PART_SCRATCH_OFFSET
#define PART_FIRMWARE_DEST_SIZE   PART_SCRATCH_SIZE
#elif defined(CONFIG_BOOT_PBLBOOT) && \
    (defined(CONFIG_FIRMWARE_AREA_RECOVERY) || CONFIG_FIRMWARE_SLOT == 1)
#define PART_FIRMWARE_DEST_OFFSET PART_FIRMWARE_SLOT_0_OFFSET
#define PART_FIRMWARE_DEST_SIZE   PART_FIRMWARE_SLOT_0_SIZE
#else
#define PART_FIRMWARE_DEST_OFFSET PART_FIRMWARE_SLOT_1_OFFSET
#define PART_FIRMWARE_DEST_SIZE   PART_FIRMWARE_SLOT_1_SIZE
#endif
#define PART_FIRMWARE_DEST PBL_FLASH_PARTITION(PART_FIRMWARE_DEST)

//! A PRF also has a valid boot header. Keep it away from the slot base, where pblboot
//! would otherwise select it as a normal firmware before we could install it.
#define PART_PRF_STAGING_SIZE PART_SAFE_FIRMWARE_SIZE
#ifdef PART_SCRATCH_OFFSET
#define PART_PRF_STAGING_OFFSET PART_SCRATCH_OFFSET
static_assert(PART_PRF_STAGING_SIZE <= PART_SCRATCH_SIZE);
#else
static_assert(PART_PRF_STAGING_SIZE < PART_FIRMWARE_DEST_SIZE);
#define PART_PRF_STAGING_OFFSET \
  (PART_FIRMWARE_DEST_OFFSET + PART_FIRMWARE_DEST_SIZE - PART_PRF_STAGING_SIZE)
#endif
#define PART_PRF_STAGING PBL_FLASH_PARTITION(PART_PRF_STAGING)

#ifndef CONFIG_BOOT_PBLBOOT
typedef struct PBL_PACKED FirmwareDescription {
  uint32_t description_length;
  uint32_t firmware_length;
  uint32_t checksum;
} FirmwareDescription;

FirmwareDescription firmware_storage_read_firmware_description(uint32_t firmware_start_address);

bool firmware_storage_check_valid_firmware_description(
    uint32_t firmware_start_address, const FirmwareDescription *firmware_description);
#else

#define FIRMWARE_HEADER_MAGIC 0x96f3b83d

typedef struct PBL_PACKED FirmwareHeader {
  uint32_t magic;
  uint32_t header_length;
  uint64_t fw_timestamp;
  uint32_t fw_start;
  uint32_t fw_length;
  uint32_t fw_crc;
} FirmwareHeader;

//! Cortex-M reset handlers must be Thumb code linked into the destination image.
static inline bool firmware_storage_valid_reset_vector(uint32_t vector, uint32_t base,
                                                       uint32_t length) {
  return (vector & 1U) && (vector & ~1U) - base < length;
}

FirmwareHeader firmware_storage_read_firmware_header(uint32_t address);
bool firmware_storage_check_valid_firmware_header(uint32_t address, const FirmwareHeader *header);

void firmware_storage_invalidate_firmware_slot(uint8_t slot);
#endif
