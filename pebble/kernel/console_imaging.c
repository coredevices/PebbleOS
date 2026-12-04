/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/board/partitions.h>
#include <pbl/console/imaging.h>
#include <pbl/drivers/flash.h>

#include <resource/resource_storage_flash.h>
#include <system/bootbits.h>

// IDs used by pbl image_recovery and pbl image_resources.

static int prv_recovery_query(uint32_t *address, uint32_t *size) {
  // A query means the region is about to be written.
  (void)pbl_flash_unprotect(FLASH);
  *address = PART_SAFE_FIRMWARE_OFFSET;
  *size = PART_SAFE_FIRMWARE_SIZE;
  return 0;
}

static int prv_recovery_finalize(void) {
  (void)pbl_flash_partition_protect(PART_SAFE_FIRMWARE);
  return 0;
}

PBL_CONSOLE_IMAGING_REGION_DEFINE(recovery, 1, prv_recovery_query, prv_recovery_finalize);

static int prv_resources_query(uint32_t *address, uint32_t *size) {
  const SystemResourceBank *bank = resource_storage_flash_get_unused_bank();
  *address = bank->begin;
  *size = bank->end - bank->begin;
  return 0;
}

static int prv_resources_finalize(void) {
  boot_bit_set(BOOT_BIT_NEW_SYSTEM_RESOURCES_AVAILABLE);
  return 0;
}

PBL_CONSOLE_IMAGING_REGION_DEFINE(resources, 2, prv_resources_query, prv_resources_finalize);
