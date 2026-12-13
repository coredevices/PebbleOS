/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/flash.h>
#include <pbl/logging/logging.h>

#include <pebble/system/firmware_storage.h>

#ifndef CONFIG_BOOT_PBLBOOT
FirmwareDescription firmware_storage_read_firmware_description(uint32_t firmware_start_address) {
  FirmwareDescription firmware_description;
  int ret = pbl_flash_read(FLASH, firmware_start_address, (uint8_t *)&firmware_description,
                           sizeof(FirmwareDescription));
  if (ret < 0) {
    PBL_LOG_ERR("Firmware description read failed (%d)", ret);
    return (FirmwareDescription){};
  }

  return firmware_description;
}

bool firmware_storage_check_valid_firmware_description(
    uint32_t start_address, const FirmwareDescription *firmware_description) {
  if (firmware_description->description_length != sizeof(FirmwareDescription)) {
    // Corrupted description
    return false;
  }

  // Log around this operation, as it can take some time (hundreds of ms)
  PBL_LOG_DBG("CRCing recovery...");

  start_address += sizeof(FirmwareDescription);
  uint32_t calculated_crc;
  int ret =
      pbl_flash_crc32(FLASH, start_address, firmware_description->firmware_length, &calculated_crc);
  if (ret != 0) {
    PBL_LOG_ERR("Firmware CRC failed (%d)", ret);
    return false;
  }

  PBL_LOG_DBG("CRCing recovery... done");

  return calculated_crc == firmware_description->checksum;
}
#else
FirmwareHeader firmware_storage_read_firmware_header(uint32_t address) {
  FirmwareHeader header;
  int ret = pbl_flash_read(FLASH, address, (uint8_t *)&header, sizeof(FirmwareHeader));
  if (ret < 0) {
    PBL_LOG_ERR("Firmware header read failed (%d)", ret);
    return (FirmwareHeader){};
  }
  return header;
}

bool firmware_storage_check_valid_firmware_header(uint32_t address, const FirmwareHeader *header) {
  if (header->magic != FIRMWARE_HEADER_MAGIC || header->header_length != sizeof(FirmwareHeader)) {
    // Corrupted header
    return false;
  }

  // Log around this operation, as it can take some time (hundreds of ms)
  PBL_LOG_DBG("CRCing recovery...");

  uint32_t calculated_crc;
  int ret = pbl_flash_crc32(FLASH, address + header->fw_start, header->fw_length, &calculated_crc);
  if (ret != 0) {
    PBL_LOG_ERR("Firmware CRC failed (%d)", ret);
    return false;
  }

  PBL_LOG_DBG("CRCing recovery... done");

  return calculated_crc == header->fw_crc;
}

void firmware_storage_invalidate_firmware_slot(uint8_t slot) {
  const struct pbl_flash_partition part =
      (slot == 0U) ? PART_FIRMWARE_SLOT_0 : PART_FIRMWARE_SLOT_1;

  int ret = pbl_flash_partition_erase(part, 0U, SUBSECTOR_SIZE_BYTES);
  if (ret != 0) {
    PBL_LOG_ERR("Could not invalidate firmware slot %u (%d)", slot, ret);
  }
}

#endif