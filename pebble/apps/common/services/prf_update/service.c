/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/board/partitions.h>
#include <pbl/drivers/flash.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>

#include <pebble/boot/bootbit.h>
#include <pebble/services/prf_update.h>
#include <pebble/system/firmware_metadata.h>
#include <pebble/system/firmware_storage.h>

PBL_LOG_MODULE_DEFINE(service_prf_update, CONFIG_SERVICE_PRF_UPDATE_LOG_LEVEL);

static void prv_finish(void) {
  (void)bootbit_clear(BOOTBIT_NEW_PRF_AVAILABLE);
  (void)bootbit_prf_update_fail_count_set(0U);
}

#ifdef CONFIG_SERVICE_PRF_UPDATE_INSTALL
typedef enum PrfUpdateResult {
  //! The PRF slot holds the staged firmware.
  PrfUpdateResultDone,
  //! The staged image can never be installed.
  PrfUpdateResultRejected,
  //! Copying to the PRF slot failed.
  PrfUpdateResultCopyFailed,
} PrfUpdateResult;

// Whether the image ends with the metadata of a recovery firmware for this board
static bool prv_is_prf_for_this_board(uint32_t total_length) {
  FirmwareMetadata metadata;

  if (pbl_flash_partition_read(PART_PRF_STAGING, total_length - sizeof(metadata), &metadata,
                               sizeof(metadata)) != 0) {
    return false;
  }

  return metadata.metadata_version == FW_METADATA_CURRENT_STRUCT_VERSION &&
         metadata.is_recovery_firmware &&
         (FIRMWARE_METADATA_HW_PLATFORM == FirmwareMetadataPlatformUnknown ||
          metadata.hw_platform == FIRMWARE_METADATA_HW_PLATFORM);
}

#ifdef CONFIG_BOOT_PBLBOOT
typedef FirmwareHeader StagedHeader;

static bool prv_valid_reset_vector(uint32_t start, uint32_t length) {
  uint32_t vector;
  if (pbl_flash_partition_read(PART_PRF_STAGING, start + sizeof(uint32_t), &vector,
                               sizeof(vector)) != 0) {
    return false;
  }

  const uint32_t base = CONFIG_FLASH_BASE + PART_SAFE_FIRMWARE_OFFSET + start;
  return firmware_storage_valid_reset_vector(vector, base, length);
}
#else
typedef FirmwareDescription StagedHeader;
#endif

// Check bounds before computing a CRC over lengths supplied by the sender.
static uint32_t prv_read_staged(StagedHeader *header) {
#ifdef CONFIG_BOOT_PBLBOOT
  *header = firmware_storage_read_firmware_header(PART_PRF_STAGING_OFFSET);
  const uint32_t start = header->fw_start;
  const uint32_t length = header->fw_length;
  if (start != CONFIG_FIRMWARE_OFFSET) {
    return 0;
  }
#else
  *header = firmware_storage_read_firmware_description(PART_PRF_STAGING_OFFSET);
  const uint32_t start = sizeof(*header);
  const uint32_t length = header->firmware_length;
#endif

  if (start > PART_PRF_STAGING_SIZE || length > PART_PRF_STAGING_SIZE - start ||
      length < sizeof(FirmwareMetadata) || !prv_is_prf_for_this_board(start + length)) {
    return 0;
  }

#ifdef CONFIG_BOOT_PBLBOOT
  if (!prv_valid_reset_vector(start, length) ||
      !firmware_storage_check_valid_firmware_header(PART_PRF_STAGING_OFFSET, header)) {
    return 0;
  }
#else
  if (!firmware_storage_check_valid_firmware_description(PART_PRF_STAGING_OFFSET, header)) {
    return 0;
  }
#endif

  return start + length;
}

bool prf_update_validate(uint32_t staged_size) {
  StagedHeader header;
  return staged_size != 0 && prv_read_staged(&header) == staged_size;
}

static bool prv_slot_payload_valid(const StagedHeader *header) {
#ifdef CONFIG_BOOT_PBLBOOT
  return firmware_storage_check_valid_firmware_header(PART_SAFE_FIRMWARE_OFFSET, header);
#else
  return firmware_storage_check_valid_firmware_description(PART_SAFE_FIRMWARE_OFFSET, header);
#endif
}

// A copy that finished before its request was cleared must not erase the only PRF again.
static bool prv_slot_holds(const StagedHeader *header) {
  StagedHeader current;
  return pbl_flash_partition_read(PART_SAFE_FIRMWARE, 0U, &current, sizeof(current)) == 0 &&
         memcmp(&current, header, sizeof(current)) == 0 && prv_slot_payload_valid(header);
}

static bool prv_copy(const StagedHeader *header, uint32_t total_length) {
  uint8_t buffer[512];

  if (pbl_flash_partition_erase(PART_SAFE_FIRMWARE, 0U, total_length) != 0) {
    return false;
  }

  // Leave the header erased until the payload has been written and verified in place.
  for (uint32_t offset = sizeof(*header); offset < total_length; offset += sizeof(buffer)) {
    const uint32_t chunk_size = PBL_MIN(sizeof(buffer), total_length - offset);

    if (pbl_flash_partition_read(PART_PRF_STAGING, offset, buffer, chunk_size) != 0 ||
        pbl_flash_partition_write(PART_SAFE_FIRMWARE, offset, buffer, chunk_size) != 0) {
      return false;
    }
  }

  if (!prv_slot_payload_valid(header)) {
    return false;
  }

  StagedHeader copied;
  return pbl_flash_partition_write(PART_SAFE_FIRMWARE, 0U, header, sizeof(*header)) == 0 &&
         pbl_flash_partition_read(PART_SAFE_FIRMWARE, 0U, &copied, sizeof(copied)) == 0 &&
         memcmp(&copied, header, sizeof(copied)) == 0;
}

static PrfUpdateResult prv_do_update(void) {
  StagedHeader header;
  const uint32_t total_length = prv_read_staged(&header);
  if (!total_length) {
    PBL_LOG_WRN("Invalid staged recovery firmware");
    return PrfUpdateResultRejected;
  }

  if (prv_slot_holds(&header)) {
    PBL_LOG_DBG("Recovery firmware already installed");
    return PrfUpdateResultDone;
  }

  PBL_LOG_INFO("Updating PRF!");
  if (pbl_flash_unprotect(FLASH) != 0) {
    return PrfUpdateResultCopyFailed;
  }
  const bool verified = prv_copy(&header, total_length);
  (void)pbl_flash_partition_protect(PART_SAFE_FIRMWARE);

  if (!verified) {
    PBL_LOG_WRN("Recovery firmware copy failed!");
    return PrfUpdateResultCopyFailed;
  }

  PBL_LOG_DBG("Done!");

  return PrfUpdateResultDone;
}

// Keeps the request for another try on the next boot, up to three tries in all
static void prv_copy_failed(void) {
  unsigned int failures = bootbit_prf_update_fail_count_get() + 1U;

  if (failures >= BOOTBIT_PRF_UPDATE_FAIL_COUNT_MAX) {
    PBL_LOG_ERR("Recovery firmware copy failed 3 times, giving up");
    prv_finish();
    return;
  }

  (void)bootbit_prf_update_fail_count_set(failures);
  PBL_LOG_WRN("Retrying the recovery firmware copy on the next boot");
}
#endif

void check_prf_update(void) {
  if (!bootbit_test(BOOTBIT_NEW_PRF_AVAILABLE)) {
    return;
  }

#ifdef CONFIG_SERVICE_PRF_UPDATE_INSTALL
  if (prv_do_update() == PrfUpdateResultCopyFailed) {
    prv_copy_failed();
    return;
  }
#endif

  prv_finish();
}
