/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/board/partitions.h>
#include <pbl/drivers/flash.h>
#include <pbl/util/bits.h>
#include <pbl/util/units.h>

#include <fake_bootbit.h>
#include <fake_spi_flash.h>
#include <pbl_test.h>
#include <pebble/services/prf_update.h>
#include <pebble/system/firmware_metadata.h>
#include <pebble/system/firmware_storage.h>

#ifdef CONFIG_BOOT_PBLBOOT
typedef FirmwareHeader StagedHeader;
#define PAYLOAD_START CONFIG_FIRMWARE_OFFSET
#else
typedef FirmwareDescription StagedHeader;
#define PAYLOAD_START sizeof(StagedHeader)
#endif

#define FIRMWARE_LENGTH 4096U
#define TOTAL_LENGTH    (PAYLOAD_START + FIRMWARE_LENGTH)

static const uint32_t PENDING_BITS = PBL_BIT(BOOTBIT_NEW_PRF_AVAILABLE) |
                                     PBL_BIT(BOOTBIT_PRF_UPDATE_FAIL_STRIKE_ONE) |
                                     PBL_BIT(BOOTBIT_PRF_UPDATE_FAIL_STRIKE_TWO);

// Whether the CRC of the staged image, and of the copy in the PRF slot, hold
static bool s_staged_crc_ok;
static bool s_staged_crc_checked;
static bool s_slot_crc_ok;

// Fakes
//////////////////////////////////////////////////////////

static StagedHeader prv_read_header(uint32_t address) {
  StagedHeader header;

  pbl_test_assert_eq(pbl_flash_read(FLASH, address, &header, sizeof(header)), 0);
  return header;
}

static bool prv_check_valid(uint32_t firmware_start_address) {
  if (firmware_start_address == PART_PRF_STAGING_OFFSET) {
    s_staged_crc_checked = true;
    return s_staged_crc_ok;
  }

  pbl_test_assert_eq(firmware_start_address, PART_SAFE_FIRMWARE_OFFSET);
  return s_slot_crc_ok;
}

#ifdef CONFIG_BOOT_PBLBOOT
FirmwareHeader firmware_storage_read_firmware_header(uint32_t address) {
  return prv_read_header(address);
}

bool firmware_storage_check_valid_firmware_header(uint32_t address, const FirmwareHeader *header) {
  return prv_check_valid(address);
}
#else
FirmwareDescription firmware_storage_read_firmware_description(uint32_t firmware_start_address) {
  return prv_read_header(firmware_start_address);
}

bool firmware_storage_check_valid_firmware_description(
    uint32_t firmware_start_address, const FirmwareDescription *firmware_description) {
  return prv_check_valid(firmware_start_address);
}
#endif

// Helpers
//////////////////////////////////////////////////////////

static void prv_stage(uint32_t total_length, bool is_recovery_firmware) {
#ifdef CONFIG_BOOT_PBLBOOT
  const StagedHeader header = {
    .magic = FIRMWARE_HEADER_MAGIC,
    .header_length = sizeof(StagedHeader),
    .fw_start = PAYLOAD_START,
    .fw_length = total_length - PAYLOAD_START,
  };
#else
  const StagedHeader header = {
    .description_length = sizeof(StagedHeader),
    .firmware_length = total_length - PAYLOAD_START,
  };
#endif
  const FirmwareMetadata metadata = {
    .is_recovery_firmware = is_recovery_firmware,
    .hw_platform = FIRMWARE_METADATA_HW_PLATFORM,
    .metadata_version = FW_METADATA_CURRENT_STRUCT_VERSION,
  };

  pbl_test_assert_eq(pbl_flash_erase(FLASH, PART_PRF_STAGING_OFFSET, PBL_KIB(64)), 0);
  pbl_test_assert_eq(pbl_flash_write(FLASH, PART_PRF_STAGING_OFFSET, &header, sizeof(header)), 0);
#ifdef CONFIG_BOOT_PBLBOOT
  const uint32_t vector = CONFIG_FLASH_BASE + PART_SAFE_FIRMWARE_OFFSET + PAYLOAD_START + 0x101U;
  pbl_test_assert_eq(
      pbl_flash_partition_write(PART_PRF_STAGING, PAYLOAD_START + 4U, &vector, sizeof(vector)), 0);
#endif
  if (total_length <= PBL_KIB(64)) {
    pbl_test_assert_eq(
        pbl_flash_write(FLASH, PART_PRF_STAGING_OFFSET + total_length - sizeof(metadata), &metadata,
                        sizeof(metadata)),
        0);
  }
  (void)bootbit_set(BOOTBIT_NEW_PRF_AVAILABLE);
}

static bool prv_slot_holds_staged(void) {
  static uint8_t staged[TOTAL_LENGTH];
  static uint8_t slot[TOTAL_LENGTH];

  pbl_test_assert_eq(pbl_flash_read(FLASH, PART_PRF_STAGING_OFFSET, staged, sizeof(staged)), 0);
  pbl_test_assert_eq(pbl_flash_read(FLASH, PART_SAFE_FIRMWARE_OFFSET, slot, sizeof(slot)), 0);
  return memcmp(staged, slot, sizeof(staged)) == 0;
}

// Tests
//////////////////////////////////////////////////////////

PBL_TEST_SETUP(prf_update) {
  fake_spi_flash_init(0, PART_SAFE_FIRMWARE_OFFSET + PART_SAFE_FIRMWARE_SIZE);
  fake_bootbit_reset();
  s_staged_crc_ok = true;
  s_staged_crc_checked = false;
  s_slot_crc_ok = true;
}

PBL_TEST_TEARDOWN(prf_update) {
  fake_spi_flash_cleanup();
}

PBL_TEST(prf_update, nothing_pending) {
  check_prf_update();

  pbl_test_assert_eq(fake_flash_erase_count(), 0);
  pbl_test_assert_eq(fake_bootbit_get(), 0);
}

PBL_TEST(prf_update, good_image_is_copied) {
  prv_stage(TOTAL_LENGTH, true);

  pbl_test_assert(prf_update_validate(TOTAL_LENGTH));
  pbl_test_assert(!prf_update_validate(TOTAL_LENGTH + 1U));
  check_prf_update();

  pbl_test_assert(prv_slot_holds_staged());
  pbl_test_assert_eq(fake_bootbit_get() & PENDING_BITS, 0);
}

PBL_TEST(prf_update, installed_image_is_not_copied_again) {
  prv_stage(TOTAL_LENGTH, true);
  check_prf_update();
  pbl_test_assert(prv_slot_holds_staged());
  const uint32_t erases = fake_flash_erase_count();

  // Reset after the copy, before the request was cleared
  (void)bootbit_set(BOOTBIT_NEW_PRF_AVAILABLE);
  check_prf_update();

  pbl_test_assert_eq(fake_flash_erase_count(), erases);
  pbl_test_assert(prv_slot_holds_staged());
  pbl_test_assert_eq(fake_bootbit_get() & PENDING_BITS, 0);
}

PBL_TEST(prf_update, corrupt_installed_image_is_copied_again) {
  prv_stage(TOTAL_LENGTH, true);
  check_prf_update();
  const uint32_t erases = fake_flash_erase_count();

  (void)bootbit_set(BOOTBIT_NEW_PRF_AVAILABLE);
  s_slot_crc_ok = false;
  check_prf_update();

  pbl_test_assert(fake_flash_erase_count() > erases);
  pbl_test_assert(bootbit_test(BOOTBIT_NEW_PRF_AVAILABLE));
}

PBL_TEST(prf_update, bad_crc_is_dropped) {
  prv_stage(TOTAL_LENGTH, true);
  s_staged_crc_ok = false;
  const uint32_t erases = fake_flash_erase_count();

  check_prf_update();

  pbl_test_assert_eq(fake_flash_erase_count(), erases);
  pbl_test_assert_eq(fake_bootbit_get() & PENDING_BITS, 0);
}

PBL_TEST(prf_update, too_large_is_dropped) {
  prv_stage(PART_SAFE_FIRMWARE_SIZE + 1U, true);
  const uint32_t erases = fake_flash_erase_count();

  check_prf_update();

  pbl_test_assert(!s_staged_crc_checked);
  pbl_test_assert_eq(fake_flash_erase_count(), erases);
  pbl_test_assert_eq(fake_bootbit_get() & PENDING_BITS, 0);
}

#ifdef CONFIG_BOOT_PBLBOOT
PBL_TEST(prf_update, wrapped_payload_is_dropped_before_crc) {
  const StagedHeader header = {
    .magic = FIRMWARE_HEADER_MAGIC,
    .header_length = sizeof(header),
    .fw_start = PAYLOAD_START,
    .fw_length = UINT32_MAX,
  };
  pbl_test_assert_eq(pbl_flash_partition_write(PART_PRF_STAGING, 0, &header, sizeof(header)), 0);
  (void)bootbit_set(BOOTBIT_NEW_PRF_AVAILABLE);

  check_prf_update();

  pbl_test_assert(!s_staged_crc_checked);
  pbl_test_assert_eq(fake_flash_erase_count(), 0);
  pbl_test_assert_eq(fake_bootbit_get() & PENDING_BITS, 0);
}

PBL_TEST(prf_update, invalid_reset_vector_keeps_original_prf) {
  prv_stage(TOTAL_LENGTH, true);
  const uint32_t vector = 0;
  pbl_test_assert_eq(
      pbl_flash_partition_write(PART_PRF_STAGING, PAYLOAD_START + 4U, &vector, sizeof(vector)), 0);
  const uint32_t erases = fake_flash_erase_count();

  pbl_test_assert(!prf_update_validate(TOTAL_LENGTH));
  check_prf_update();

  pbl_test_assert_eq(fake_flash_erase_count(), erases);
  pbl_test_assert_eq(fake_bootbit_get() & PENDING_BITS, 0);
}
#endif

PBL_TEST(prf_update, normal_firmware_is_dropped) {
  prv_stage(TOTAL_LENGTH, false);
  const uint32_t erases = fake_flash_erase_count();

  check_prf_update();

  pbl_test_assert_eq(fake_flash_erase_count(), erases);
  pbl_test_assert_eq(fake_bootbit_get() & PENDING_BITS, 0);
}

PBL_TEST(prf_update, failed_copy_is_retried_twice) {
  prv_stage(TOTAL_LENGTH, true);
  s_slot_crc_ok = false;
  const uint32_t erases = fake_flash_erase_count();

  check_prf_update();
  pbl_test_assert(pbl_flash_is_erased(FLASH, PART_SAFE_FIRMWARE_OFFSET, sizeof(StagedHeader)));
  pbl_test_assert_eq(
      fake_bootbit_get() & PENDING_BITS,
      PBL_BIT(BOOTBIT_NEW_PRF_AVAILABLE) | PBL_BIT(BOOTBIT_PRF_UPDATE_FAIL_STRIKE_ONE));

  check_prf_update();
  pbl_test_assert_eq(
      fake_bootbit_get() & PENDING_BITS,
      PBL_BIT(BOOTBIT_NEW_PRF_AVAILABLE) | PBL_BIT(BOOTBIT_PRF_UPDATE_FAIL_STRIKE_TWO));

  check_prf_update();
  pbl_test_assert_eq(fake_bootbit_get() & PENDING_BITS, 0);
  const uint32_t erases_after_three = fake_flash_erase_count();
  pbl_test_assert(erases_after_three > erases);

  // Given up: later boots leave the slot alone
  check_prf_update();
  pbl_test_assert_eq(fake_flash_erase_count(), erases_after_three);
}

PBL_TEST(prf_update, failed_payload_write_leaves_header_erased_and_staging_retryable) {
  prv_stage(TOTAL_LENGTH, true);
  const uint32_t address = PART_SAFE_FIRMWARE_OFFSET + PAYLOAD_START + 768U;
  fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_WRITE, address, address + 1U, -EIO);

  check_prf_update();

  pbl_test_assert(pbl_flash_is_erased(FLASH, PART_SAFE_FIRMWARE_OFFSET, sizeof(StagedHeader)));
  pbl_test_assert(bootbit_test(BOOTBIT_NEW_PRF_AVAILABLE));
  pbl_test_assert(prf_update_validate(TOTAL_LENGTH));
  fake_spi_flash_set_failure(0, 0, 0, 0);
  check_prf_update();
  pbl_test_assert(prv_slot_holds_staged());
  pbl_test_assert_eq(fake_bootbit_get() & PENDING_BITS, 0);
}

PBL_TEST(prf_update, retry_success_clears_strikes) {
  prv_stage(TOTAL_LENGTH, true);
  s_slot_crc_ok = false;

  check_prf_update();
  pbl_test_assert(fake_bootbit_get() & PBL_BIT(BOOTBIT_PRF_UPDATE_FAIL_STRIKE_ONE));

  s_slot_crc_ok = true;
  check_prf_update();

  pbl_test_assert(prv_slot_holds_staged());
  pbl_test_assert_eq(fake_bootbit_get() & PENDING_BITS, 0);
}
