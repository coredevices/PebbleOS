/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/board/partitions.h>
#include <pbl/crc/crc.h>
#include <pbl/drivers/flash.h>

#include <fake_spi_flash.h>
#include <fff.h>
#include <pbl_test.h>
#include <pebble/resource/resource_storage_flash.h>
#include <pebble/services/put_bytes/put_bytes.h>
#include <pebble/services/put_bytes/put_bytes_storage_raw.h>
#include <pebble/system/firmware_storage.h>

FAKE_VOID_FUNC(put_bytes_set_response_time, enum pbl_bt_response_time_state, uint16_t);

#define RES_BANK_BEGIN PART_SYSTEM_RESOURCES_BANK_1_OFFSET
#define RES_BANK_END   (PART_SYSTEM_RESOURCES_BANK_1_OFFSET + PBL_KIB(16))

const SystemResourceBank *resource_storage_flash_get_unused_bank(void) {
  static const SystemResourceBank bank = {
    .begin = RES_BANK_BEGIN,
    .end = RES_BANK_END,
  };
  return &bank;
}

// Firmware images leave room for their description, except with pblboot
#ifdef CONFIG_BOOT_PBLBOOT
#define FW_START_OFFSET 0U
#else
#define FW_START_OFFSET sizeof(FirmwareDescription)
#endif

static uint8_t s_data[5000];

PBL_TEST_SETUP(put_bytes_storage_raw) {
  RESET_FAKE(put_bytes_set_response_time);
  FFF_RESET_HISTORY();
  fake_spi_flash_init(0, PART_DEBUG_DB_OFFSET + PART_DEBUG_DB_SIZE);
  for (size_t i = 0; i < sizeof(s_data); i++) {
    s_data[i] = (uint8_t)(i * 7 + 1);
  }
}

PBL_TEST_TEARDOWN(put_bytes_storage_raw) {
  fake_spi_flash_cleanup();
}

PBL_TEST(put_bytes_storage_raw, max_size) {
  pbl_test_assert_eq(pb_storage_raw_get_max_size(ObjectFirmware),
                     PART_FIRMWARE_DEST_SIZE - FW_START_OFFSET);
  pbl_test_assert_eq(pb_storage_raw_get_max_size(ObjectRecovery),
                     PART_SAFE_FIRMWARE_SIZE - FW_START_OFFSET);
  pbl_test_assert_eq(pb_storage_raw_get_max_size(ObjectSysResources),
                     RES_BANK_END - RES_BANK_BEGIN);
}

PBL_TEST(put_bytes_storage_raw, init_erases_and_lowers_responsiveness) {
  const uint8_t junk[4] = {1, 2, 3, 4};
  pbl_flash_write(FLASH, RES_BANK_BEGIN + 100, junk, sizeof(junk));

  PutBytesStorage storage = {0};
  pbl_test_assert(pb_storage_raw_init(&storage, ObjectSysResources, 1000, nullptr, 0));
  pbl_test_assert_eq(storage.current_offset, 0);
  pbl_test_assert(pbl_flash_is_erased(FLASH, RES_BANK_BEGIN, RES_BANK_END - RES_BANK_BEGIN));

  // Lowered for the erase only, then restored
  pbl_test_assert_eq(put_bytes_set_response_time_fake.call_count, 2);
  pbl_test_assert_eq(put_bytes_set_response_time_fake.arg0_history[0], PBL_BT_RESPONSE_TIME_MIN);
  pbl_test_assert_eq(put_bytes_set_response_time_fake.arg1_history[0], 0);
  pbl_test_assert_eq(put_bytes_set_response_time_fake.arg1_history[1],
                     PUT_BYTES_FAST_LINK_TIMEOUT_S);

  pb_storage_raw_deinit(&storage, true);
  pbl_test_assert_eq(put_bytes_set_response_time_fake.call_count, 3);
  pbl_test_assert_eq(put_bytes_set_response_time_fake.arg1_val, PUT_BYTES_FAST_LINK_TIMEOUT_S);
}

PBL_TEST(put_bytes_storage_raw, firmware_write_and_crc) {
  PutBytesStorage storage = {0};
  pbl_test_assert(pb_storage_raw_init(&storage, ObjectFirmware, sizeof(s_data), nullptr, 0));
  pbl_test_assert_eq(storage.current_offset, FW_START_OFFSET);

#ifdef CONFIG_BOOT_PBLBOOT
  const uint32_t vector =
      CONFIG_FLASH_BASE + PART_FIRMWARE_DEST_OFFSET + CONFIG_FIRMWARE_OFFSET + 9U;
  memcpy(s_data + CONFIG_FIRMWARE_OFFSET + 4U, &vector, sizeof(vector));
#endif
  pbl_test_assert_eq(pb_storage_raw_write(&storage, storage.current_offset, s_data, sizeof(s_data)),
                     0);
  storage.current_offset += sizeof(s_data);

  uint8_t out[sizeof(s_data)];
  pbl_flash_read(FLASH, PART_FIRMWARE_DEST_OFFSET + FW_START_OFFSET, out, sizeof(out));
  pbl_test_assert_mem_eq(out, s_data, sizeof(s_data));

  // The CRCs leave the description out
  uint32_t crc;
  pbl_test_assert_eq(pb_storage_raw_calculate_crc(&storage, PutBytesCrcType_Legacy, &crc), 0);
  pbl_test_assert_eq(crc, pbl_crc32_legacy(s_data, sizeof(s_data)));
  pbl_test_assert_eq(pb_storage_raw_calculate_crc(&storage, PutBytesCrcType_CRC32, &crc), 0);
  pbl_test_assert_eq(crc, pbl_crc32(0, s_data, sizeof(s_data)));
}

#ifdef CONFIG_BOOT_PBLBOOT
PBL_TEST(put_bytes_storage_raw, normal_transfer_rejects_a_prf_even_across_packets) {
  PutBytesStorage storage = {0};
  const uint32_t vector =
      CONFIG_FLASH_BASE + PART_SAFE_FIRMWARE_OFFSET + CONFIG_FIRMWARE_OFFSET + 9U;
  const uint32_t position = CONFIG_FIRMWARE_OFFSET + 4U;
  memcpy(s_data + position, &vector, sizeof(vector));
  for (uint32_t split = position; split <= position + 3U; ++split) {
    pbl_test_assert(pb_storage_raw_init(&storage, ObjectFirmware, sizeof(s_data), nullptr, 0));
    pbl_test_assert_eq(pb_storage_raw_write(&storage, 0, s_data, split), 0);
    pbl_test_assert(pb_storage_raw_write(&storage, split, s_data + split, sizeof(s_data) - split) <
                    0);
    pbl_test_assert(pbl_flash_is_erased(FLASH, PART_FIRMWARE_DEST_OFFSET + split, 1));
  }

  // An interrupted transfer from an older build may already contain the vector.
  pbl_test_assert_eq(
      pbl_flash_partition_write(PART_FIRMWARE_DEST, position, &vector, sizeof(vector)), 0);
  pbl_test_assert(!pb_storage_raw_init(&storage, ObjectFirmware, 10, nullptr, position + 4U));
}
#endif

PBL_TEST(put_bytes_storage_raw, prf_transfer_never_publishes_a_slot_header) {
  PutBytesStorage storage = {0};
  const uint32_t old_header = 0x96f3b83d;
  pbl_test_assert_eq(
      pbl_flash_write(FLASH, PART_FIRMWARE_DEST_OFFSET, &old_header, sizeof(old_header)), 0);
  pbl_test_assert(!pb_storage_raw_init(&storage, ObjectRecovery, 1, nullptr, 4));
  pbl_test_assert(pb_storage_raw_init(&storage, ObjectRecovery, sizeof(s_data), nullptr, 0));
  pbl_test_assert_eq(pb_storage_raw_write(&storage, storage.current_offset, s_data, sizeof(s_data)),
                     0);
  pbl_test_assert(pbl_flash_is_erased(FLASH, PART_FIRMWARE_DEST_OFFSET, SUBSECTOR_SIZE_BYTES));

  PbInstallStatus status;
  pbl_test_assert(pb_storage_raw_get_status(ObjectRecovery, &status));
  pbl_test_assert_eq(status.num_bytes_written, sizeof(s_data) - 1U);
  pbl_test_assert_eq(status.crc_of_bytes, pbl_crc32_legacy(s_data, status.num_bytes_written));
#ifdef CONFIG_BOOT_PBLBOOT
  pbl_test_assert(!pb_storage_raw_get_status(ObjectFirmware, &status));
#endif
  const uint32_t offset = sizeof(s_data) - 1U;
  pbl_test_assert(pb_storage_raw_init(&storage, ObjectRecovery, 1U, nullptr, offset));
  pbl_test_assert_eq(pb_storage_raw_write(&storage, storage.current_offset, s_data + offset, 1), 0);
  uint8_t out[sizeof(s_data)];
  pbl_test_assert_eq(pbl_flash_partition_read(PART_PRF_STAGING, FW_START_OFFSET, out, sizeof(out)),
                     0);
  pbl_test_assert_mem_eq(out, s_data, sizeof(s_data));
  pbl_test_assert(pbl_flash_is_erased(FLASH, PART_FIRMWARE_DEST_OFFSET, SUBSECTOR_SIZE_BYTES));
}

PBL_TEST(put_bytes_storage_raw, prf_bounds_include_resumed_prefix) {
  PutBytesStorage storage = {0};
  const uint32_t max = pb_storage_raw_get_max_size(ObjectRecovery);
  pbl_test_assert(!pb_storage_raw_init(&storage, ObjectRecovery, 0, nullptr, 0));
  pbl_test_assert(!pb_storage_raw_init(&storage, ObjectRecovery, max + 1U, nullptr, 0));
  pbl_test_assert(!pb_storage_raw_init(&storage, ObjectRecovery, max, nullptr, 1));
  pbl_test_assert(!pb_storage_raw_init(&storage, ObjectRecovery, 1, nullptr, UINT32_MAX));
  pbl_test_assert_eq(fake_flash_erase_count(), 0);
  pbl_test_assert(pb_storage_raw_init(&storage, ObjectRecovery, max, nullptr, 0));
  pbl_test_assert(pb_storage_raw_write(&storage, PART_PRF_STAGING_SIZE, s_data, 1) < 0);
}

PBL_TEST(put_bytes_storage_raw, resume_does_not_erase) {
  pbl_flash_write(FLASH, RES_BANK_BEGIN, s_data, 100);

  PutBytesStorage storage = {0};
  pbl_test_assert(pb_storage_raw_init(&storage, ObjectSysResources, 1000, nullptr, 100));
  pbl_test_assert_eq(storage.current_offset, 100);
  pbl_test_assert_eq(put_bytes_set_response_time_fake.call_count, 0);

  uint8_t out[100];
  pbl_flash_read(FLASH, RES_BANK_BEGIN, out, sizeof(out));
  pbl_test_assert_mem_eq(out, s_data, sizeof(out));

  // Resuming a firmware continues after its description
  pbl_test_assert(pb_storage_raw_init(&storage, ObjectRecovery, 1000, nullptr, 10));
  pbl_test_assert_eq(storage.current_offset, FW_START_OFFSET + 10);
}

PBL_TEST(put_bytes_storage_raw, status_of_erased_bank) {
  PbInstallStatus status = {0};
  pbl_test_assert(!pb_storage_raw_get_status(ObjectSysResources, &status));
  pbl_test_assert(!pb_storage_raw_get_status(ObjectFirmware, &status));
}

PBL_TEST(put_bytes_storage_raw, status_of_partial_resources) {
  pbl_flash_write(FLASH, RES_BANK_BEGIN, s_data, sizeof(s_data));

  PbInstallStatus status = {0};
  pbl_test_assert(pb_storage_raw_get_status(ObjectSysResources, &status));
  // One byte short, so the last chunk is always sent again
  pbl_test_assert_eq(status.num_bytes_written, sizeof(s_data) - 1);
  pbl_test_assert_eq(status.crc_of_bytes, pbl_crc32_legacy(s_data, sizeof(s_data) - 1));
}

PBL_TEST(put_bytes_storage_raw, status_ignores_trailing_erased_bytes) {
  // Data ending in 0xff reads as erased up to its last programmed byte
  uint8_t data[3000];
  memset(data, 0x11, sizeof(data));
  memset(&data[2500], 0xff, sizeof(data) - 2500);
  pbl_flash_write(FLASH, PART_FIRMWARE_DEST_OFFSET + FW_START_OFFSET, data, sizeof(data));

  PbInstallStatus status = {0};
  pbl_test_assert(pb_storage_raw_get_status(ObjectFirmware, &status));
  pbl_test_assert_eq(status.num_bytes_written, 2499);
  pbl_test_assert_eq(status.crc_of_bytes, pbl_crc32_legacy(data, 2499));
}

PBL_TEST(put_bytes_storage_raw, status_of_single_byte) {
  // A single byte reports nothing written
  const uint8_t byte = 0;
  pbl_flash_write(FLASH, RES_BANK_BEGIN, &byte, 1);
  PbInstallStatus status = {0};
  pbl_test_assert(!pb_storage_raw_get_status(ObjectSysResources, &status));
  pbl_flash_write(FLASH, PART_FIRMWARE_DEST_OFFSET + FW_START_OFFSET, &byte, 1);
  pbl_test_assert(!pb_storage_raw_get_status(ObjectFirmware, &status));
}
