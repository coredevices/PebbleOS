/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/bluetooth/gap.h>
#include <pbl/bluetooth/prf_store.h>
#include <pbl/board/partitions.h>
#include <pbl/crc/crc.h>
#include <pbl/drivers/flash.h>

#include <fake_spi_flash.h>
#include <host/ble_store.h>
#include <pbl_test.h>
#include <records_layout.h>

#define NUM_SLOTS (PART_SHARED_PRF_STORAGE_SIZE / sizeof(struct prf_record))

#define SLOT_ADDR(slot) (PART_SHARED_PRF_STORAGE_OFFSET + (slot) * sizeof(struct prf_record))

#define PEER_ADDR                                \
  {                                              \
    .type = BLE_ADDR_RANDOM,                     \
    .val = {0x88, 0x77, 0x66, 0x55, 0x44, 0x33}, \
  }

static const struct ble_store_value_sec PEER = {
  .peer_addr = PEER_ADDR,
  .key_size = 16,
  .ediv = 9876,
  .rand_num = 0x1122334455667788,
  .ltk =
      {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee,
       0xff},
  .ltk_present = 1,
  .irk =
      {0xff, 0xee, 0xdd, 0xcc, 0xbb, 0xaa, 0x99, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11,
       0x00},
  .irk_present = 1,
  .authenticated = 1,
  .sc = 1,
};

static const struct ble_store_value_sec OUR = {
  .peer_addr = PEER_ADDR,
  .key_size = 16,
  .ediv = 123,
  .rand_num = 0x8877665544332211,
  .ltk =
      {0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xab, 0xac, 0xad, 0xae,
       0xaf},
  .ltk_present = 1,
  .authenticated = 1,
  .sc = 1,
};

static const char NAME[] = "Phone";

static uint8_t s_root_keys[PBL_BT_PRF_STORE_ROOT_KEY_NUM][PBL_BT_PRF_STORE_KEY_SIZE] = {
  {0x11},
  {0x22},
};

static void prv_read_slot(uint32_t slot, struct prf_record *record) {
  pbl_flash_read(FLASH, SLOT_ADDR(slot), record, sizeof(*record));
}

static bool prv_slot_is_erased(uint32_t slot) {
  struct prf_record record;
  const uint8_t *bytes = (const uint8_t *)&record;

  prv_read_slot(slot, &record);
  for (size_t i = 0; i < sizeof(record); i++) {
    if (bytes[i] != 0xff) {
      return false;
    }
  }

  return true;
}

static uint32_t prv_num_written(void) {
  uint32_t num = 0;

  for (uint32_t slot = 0; slot < NUM_SLOTS; slot++) {
    if (!prv_slot_is_erased(slot)) {
      num++;
    }
  }

  return num;
}

static void prv_assert_pairing(const char *expected_name) {
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];
  struct ble_store_value_sec peer;
  struct ble_store_value_sec our;

  memset(name, 0xaa, sizeof(name));
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(&peer, &our, name), 0);
  pbl_test_assert_str_eq(name, expected_name);

  pbl_test_assert_eq(ble_addr_cmp(&peer.peer_addr, &PEER.peer_addr), 0);
  pbl_test_assert_eq(peer.key_size, 16);
  pbl_test_assert_eq(peer.ltk_present, 1);
  pbl_test_assert_eq(peer.ediv, PEER.ediv);
  pbl_test_assert(peer.rand_num == PEER.rand_num);
  pbl_test_assert_mem_eq(peer.ltk, PEER.ltk, sizeof(peer.ltk));
  pbl_test_assert_eq(peer.irk_present, 1);
  pbl_test_assert_mem_eq(peer.irk, PEER.irk, sizeof(peer.irk));
  pbl_test_assert_eq(peer.csrk_present, 0);
  pbl_test_assert_eq(peer.sc, 1);
  pbl_test_assert_eq(peer.authenticated, 1);

  pbl_test_assert_eq(ble_addr_cmp(&our.peer_addr, &PEER.peer_addr), 0);
  pbl_test_assert_eq(our.key_size, 16);
  pbl_test_assert_eq(our.ltk_present, 1);
  pbl_test_assert_eq(our.ediv, OUR.ediv);
  pbl_test_assert(our.rand_num == OUR.rand_num);
  pbl_test_assert_mem_eq(our.ltk, OUR.ltk, sizeof(our.ltk));
  pbl_test_assert_eq(our.irk_present, 0);
  pbl_test_assert_eq(our.sc, 1);
  pbl_test_assert_eq(our.authenticated, 1);
}

static void prv_assert_root_keys(void) {
  uint8_t key[PBL_BT_PRF_STORE_KEY_SIZE];

  for (int type = 0; type < PBL_BT_PRF_STORE_ROOT_KEY_NUM; type++) {
    pbl_test_assert_eq(pbl_bt_prf_store_get_root_key(type, key), 0);
    pbl_test_assert_mem_eq(&key, &s_root_keys[type], sizeof(key));
  }
}

PBL_TEST_SETUP(prf_store_records) {
  fake_spi_flash_init(PART_SHARED_PRF_STORAGE_OFFSET, PART_SHARED_PRF_STORAGE_SIZE);
  pbl_bt_prf_store_init();
}

PBL_TEST_TEARDOWN(prf_store_records) {
  fake_spi_flash_cleanup();
}

PBL_TEST(prf_store_records, empty) {
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -ENOENT);
  pbl_test_assert_eq(pbl_bt_prf_store_get_root_key(PBL_BT_PRF_STORE_ROOT_KEY_ER, nullptr), -ENOENT);
  pbl_test_assert_eq(pbl_bt_prf_store_get_root_key(PBL_BT_PRF_STORE_ROOT_KEY_IR, nullptr), -ENOENT);

  // Nothing to erase or name: nothing is written.
  pbl_bt_prf_store_erase_pairing();
  pbl_bt_prf_store_set_pairing_name(NAME);
  pbl_test_assert_eq(prv_num_written(), 0);
}

PBL_TEST(prf_store_records, pairing) {
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);
  prv_assert_pairing(NAME);

  pbl_bt_prf_store_erase_pairing();
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -ENOENT);
}

PBL_TEST(prf_store_records, record_layout) {
  struct prf_record record;

  pbl_bt_prf_store_set_root_keys(s_root_keys);
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);
  prv_read_slot(1, &record);

  pbl_test_assert_eq(record.magic, PRF_RECORD_MAGIC);
  pbl_test_assert_eq(record.version, PRF_RECORD_VERSION);
  pbl_test_assert_eq(record.crc, pbl_crc32(0, (const uint8_t *)&record + 8, sizeof(record) - 8));
  pbl_test_assert_eq(
      record.flags, PRF_RECORD_FLAG_ROOT_KEYS | PRF_RECORD_FLAG_PAIRING | PRF_RECORD_FLAG_PEER_LTK |
                        PRF_RECORD_FLAG_PEER_IRK | PRF_RECORD_FLAG_OUR_LTK |
                        PRF_RECORD_FLAG_SECURE_CONNECTIONS | PRF_RECORD_FLAG_AUTHENTICATED);
  pbl_test_assert_eq(record.peer_addr_type, BLE_ADDR_RANDOM);
  pbl_test_assert_mem_eq(record.peer_addr, PEER.peer_addr.val, sizeof(record.peer_addr));
  pbl_test_assert_eq(record.peer_ediv, PEER.ediv);
  pbl_test_assert_eq(record.our_ediv, OUR.ediv);
  pbl_test_assert(record.peer_rand == PEER.rand_num);
  pbl_test_assert(record.our_rand == OUR.rand_num);
  pbl_test_assert_mem_eq(record.peer_ltk, PEER.ltk, sizeof(record.peer_ltk));
  pbl_test_assert_mem_eq(record.peer_irk, PEER.irk, sizeof(record.peer_irk));
  pbl_test_assert_mem_eq(record.our_ltk, OUR.ltk, sizeof(record.our_ltk));
  pbl_test_assert_mem_eq(record.root_keys, s_root_keys, sizeof(record.root_keys));
  pbl_test_assert_str_eq(record.name, NAME);
}

// A peer that distributed no LTK, and a watch that has none for it.
PBL_TEST(prf_store_records, pairing_without_ltks) {
  struct ble_store_value_sec peer = PEER;
  struct ble_store_value_sec peer_out;
  struct ble_store_value_sec our_out;

  peer.ltk_present = 0;
  pbl_bt_prf_store_set_pairing(&peer, nullptr, NAME);

  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(&peer_out, &our_out, nullptr), 0);
  pbl_test_assert_eq(peer_out.ltk_present, 0);
  pbl_test_assert_eq(peer_out.irk_present, 1);
  pbl_test_assert_eq(our_out.ltk_present, 0);
  pbl_test_assert_eq(ble_addr_cmp(&our_out.peer_addr, &PEER.peer_addr), 0);
}

PBL_TEST(prf_store_records, pairing_without_keys_is_ignored) {
  struct ble_store_value_sec peer = PEER;

  peer.ltk_present = 0;
  peer.irk_present = 0;
  pbl_bt_prf_store_set_pairing(&peer, nullptr, NAME);

  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -ENOENT);
  pbl_test_assert_eq(prv_num_written(), 0);
}

// The keys of a pairing do not stay under the next one.
PBL_TEST(prf_store_records, pairing_replaces_the_previous) {
  struct ble_store_value_sec other = {
    .peer_addr.val = {1, 2, 3, 4, 5, 6},
    .key_size = 16,
    .irk = {0x77},
    .irk_present = 1,
  };
  struct ble_store_value_sec peer;
  struct ble_store_value_sec our;
  struct prf_record record;
  static const uint8_t no_key[16];

  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);
  pbl_bt_prf_store_set_pairing(&other, nullptr, nullptr);

  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(&peer, &our, nullptr), 0);
  pbl_test_assert_eq(ble_addr_cmp(&peer.peer_addr, &other.peer_addr), 0);
  pbl_test_assert_eq(peer.ltk_present, 0);
  pbl_test_assert_eq(peer.sc, 0);
  pbl_test_assert_eq(our.ltk_present, 0);

  prv_read_slot(1, &record);
  pbl_test_assert_mem_eq(record.peer_ltk, no_key, sizeof(no_key));
  pbl_test_assert_mem_eq(record.our_ltk, no_key, sizeof(no_key));
}

PBL_TEST(prf_store_records, name) {
  struct ble_store_value_sec other = PEER;
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];

  pbl_bt_prf_store_set_pairing(&PEER, &OUR, nullptr);
  prv_assert_pairing("");

  pbl_bt_prf_store_set_pairing_name(NAME);
  prv_assert_pairing(NAME);

  // No name keeps the one there.
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, nullptr);
  prv_assert_pairing(NAME);

  // Unless it is the name of another peer.
  other.peer_addr.val[0] ^= 0xff;
  pbl_bt_prf_store_set_pairing(&other, nullptr, nullptr);
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, name), 0);
  pbl_test_assert_str_eq(name, "");
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, nullptr);

  // One that does not fit is cut, and stays terminated.
  pbl_bt_prf_store_set_pairing_name("A name of more than nineteen characters");
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, name), 0);
  pbl_test_assert_str_eq(name, "A name of more than");

  pbl_bt_prf_store_erase_pairing();
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, nullptr);
  prv_assert_pairing("");
}

PBL_TEST(prf_store_records, root_keys) {
  pbl_bt_prf_store_set_root_keys(s_root_keys);
  prv_assert_root_keys();

  // They outlive the pairing.
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);
  pbl_bt_prf_store_erase_pairing();
  prv_assert_root_keys();

  pbl_bt_prf_store_set_root_keys(nullptr);
  pbl_test_assert_eq(pbl_bt_prf_store_get_root_key(PBL_BT_PRF_STORE_ROOT_KEY_ER, nullptr), -ENOENT);
  pbl_test_assert_eq(pbl_bt_prf_store_get_root_key(PBL_BT_PRF_STORE_ROOT_KEY_IR, nullptr), -ENOENT);
}

PBL_TEST(prf_store_records, same_data_is_not_written_again) {
  pbl_bt_prf_store_set_root_keys(s_root_keys);
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);
  pbl_test_assert_eq(prv_num_written(), 2);

  pbl_bt_prf_store_set_root_keys(s_root_keys);
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, nullptr);
  pbl_bt_prf_store_set_pairing_name(NAME);
  pbl_test_assert_eq(prv_num_written(), 2);
}

PBL_TEST(prf_store_records, survives_a_restart) {
  pbl_bt_prf_store_set_root_keys(s_root_keys);
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);

  pbl_bt_prf_store_init();

  prv_assert_pairing(NAME);
  prv_assert_root_keys();

  // The next change goes after what is there.
  pbl_bt_prf_store_set_pairing_name("Other");
  pbl_test_assert_eq(prv_num_written(), 3);
  prv_assert_pairing("Other");
}

PBL_TEST(prf_store_records, wipe) {
  pbl_bt_prf_store_set_root_keys(s_root_keys);
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);

  pbl_bt_prf_store_wipe();

  pbl_test_assert_eq(prv_num_written(), 0);
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -ENOENT);
  pbl_test_assert_eq(pbl_bt_prf_store_get_root_key(PBL_BT_PRF_STORE_ROOT_KEY_IR, nullptr), -ENOENT);

  pbl_bt_prf_store_init();
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -ENOENT);
}

// More changes than the partition has slots: it is erased and goes on.
PBL_TEST(prf_store_records, wraps_when_full) {
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];

  pbl_bt_prf_store_set_root_keys(s_root_keys);
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);

  for (uint32_t i = 0; i < 3 * NUM_SLOTS; i++) {
    snprintf(name, sizeof(name), "Phone %u", (unsigned int)i);
    pbl_bt_prf_store_set_pairing_name(name);
    prv_assert_pairing(name);
    prv_assert_root_keys();
    pbl_test_assert(prv_num_written() <= NUM_SLOTS);
  }

  pbl_bt_prf_store_init();
  prv_assert_pairing(name);
  prv_assert_root_keys();
}

// A partition that is mostly used is erased at start, keeping the store.
PBL_TEST(prf_store_records, compacts_at_start) {
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];

  pbl_bt_prf_store_set_root_keys(s_root_keys);
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);
  for (uint32_t i = 2; i < NUM_SLOTS - 1; i++) {
    snprintf(name, sizeof(name), "Phone %u", (unsigned int)i);
    pbl_bt_prf_store_set_pairing_name(name);
  }
  pbl_test_assert_eq(prv_num_written(), NUM_SLOTS - 1);

  pbl_bt_prf_store_init();

  pbl_test_assert_eq(prv_num_written(), 1);
  prv_assert_pairing(name);
  prv_assert_root_keys();
}

// A partition that could not be erased still holds the store.
PBL_TEST(prf_store_records, failed_compaction_keeps_the_store) {
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];

  pbl_bt_prf_store_set_root_keys(s_root_keys);
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);
  for (uint32_t i = 2; i < NUM_SLOTS - 1; i++) {
    snprintf(name, sizeof(name), "Phone %u", (unsigned int)i);
    pbl_bt_prf_store_set_pairing_name(name);
  }

  fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_ERASE, 0U, UINT32_MAX, -EIO);
  pbl_bt_prf_store_init();
  fake_spi_flash_set_failure(0U, 0U, 0U, 0);

  pbl_test_assert_eq(prv_num_written(), NUM_SLOTS - 1);
  prv_assert_pairing(name);
  prv_assert_root_keys();

  pbl_test_assert_eq(pbl_bt_prf_store_set_pairing_name("Other"), 0);
  prv_assert_pairing("Other");
  prv_assert_root_keys();
}

// What could not be read is not known, which is not the same as not stored.
PBL_TEST(prf_store_records, read_error_is_not_missing_data) {
  pbl_bt_prf_store_set_root_keys(s_root_keys);
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);

  fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_READ, 0U, UINT32_MAX, -EIO);
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -EIO);
  pbl_test_assert_eq(pbl_bt_prf_store_get_root_key(PBL_BT_PRF_STORE_ROOT_KEY_IR, nullptr), -EIO);
  pbl_test_assert_eq(pbl_bt_prf_store_set_root_keys(nullptr), -EIO);
  pbl_test_assert_eq(pbl_bt_prf_store_set_pairing_name("Other"), -EIO);
  pbl_test_assert_eq(pbl_bt_prf_store_erase_pairing(), -EIO);

  // Nor does a start take the partition for an empty one
  pbl_bt_prf_store_init();
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -EIO);
  fake_spi_flash_set_failure(0U, 0U, 0U, 0);

  pbl_test_assert_eq(prv_num_written(), 2);
  prv_assert_pairing(NAME);
  prv_assert_root_keys();
}

PBL_TEST(prf_store_records, failed_wipe_keeps_the_store) {
  pbl_bt_prf_store_set_root_keys(s_root_keys);
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);

  fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_ERASE, 0U, UINT32_MAX, -EIO);
  pbl_test_assert_eq(pbl_bt_prf_store_wipe(), -EIO);
  fake_spi_flash_set_failure(0U, 0U, 0U, 0);

  prv_assert_pairing(NAME);
  prv_assert_root_keys();
}

// A record that was not written whole is skipped: the one before it is the store.
PBL_TEST(prf_store_records, torn_record) {
  struct prf_record record;

  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);
  pbl_bt_prf_store_set_pairing_name("Other");

  // Flash only clears bits: clear some of the last record.
  prv_read_slot(1, &record);
  memset(record.name, 0, sizeof(record.name));
  pbl_flash_write(FLASH, SLOT_ADDR(1), &record, sizeof(record));

  pbl_bt_prf_store_init();
  prv_assert_pairing(NAME);

  // The next change goes after the torn record.
  pbl_bt_prf_store_set_pairing_name("Third");
  pbl_test_assert(!prv_slot_is_erased(2));
  prv_assert_pairing("Third");

  pbl_bt_prf_store_init();
  prv_assert_pairing("Third");
}

// A record of a version to come is not read.
PBL_TEST(prf_store_records, unknown_version) {
  struct prf_record record;

  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);
  prv_read_slot(0, &record);
  record.version = PRF_RECORD_VERSION + 1;
  record.crc = pbl_crc32(0, (const uint8_t *)&record + 8, sizeof(record) - 8);

  fake_spi_flash_erase();
  pbl_flash_write(FLASH, SLOT_ADDR(0), &record, sizeof(record));
  pbl_bt_prf_store_init();

  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -ENOENT);
}

// Nor is the record before it, which it replaced.
PBL_TEST(prf_store_records, unknown_version_after_known) {
  struct prf_record record;

  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);
  prv_read_slot(0, &record);
  record.version = PRF_RECORD_VERSION + 1;
  record.crc = pbl_crc32(0, (const uint8_t *)&record + 8, sizeof(record) - 8);
  pbl_flash_write(FLASH, SLOT_ADDR(1), &record, sizeof(record));
  pbl_bt_prf_store_init();

  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -ENOENT);

  // What is written from then on is read again.
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);
  pbl_test_assert_eq(prv_num_written(), 3);
  pbl_bt_prf_store_init();
  prv_assert_pairing(NAME);
}

// A slot that does not read back as written is skipped.
PBL_TEST(prf_store_records, slot_that_does_not_take_is_skipped) {
  static const uint8_t worn[sizeof(struct prf_record)];
  struct prf_record record;

  pbl_test_assert_eq(pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME), 0);

  // Bits that are programmed stay so until an erase.
  pbl_flash_write(FLASH, SLOT_ADDR(1), worn, sizeof(worn));

  pbl_test_assert_eq(pbl_bt_prf_store_set_pairing_name("Other"), 0);
  prv_assert_pairing("Other");
  prv_read_slot(2, &record);
  pbl_test_assert_str_eq(record.name, "Other");

  pbl_bt_prf_store_init();
  prv_assert_pairing("Other");
}

// What another layout, or nothing, left in the partition.
PBL_TEST(prf_store_records, garbage) {
  static uint8_t garbage[PART_SHARED_PRF_STORAGE_SIZE];

  memset(garbage, 0x17, sizeof(garbage));
  pbl_flash_write(FLASH, PART_SHARED_PRF_STORAGE_OFFSET, garbage, sizeof(garbage));

  pbl_bt_prf_store_init();

  pbl_test_assert_eq(prv_num_written(), 0);
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -ENOENT);

  pbl_bt_prf_store_set_pairing(&PEER, &OUR, NAME);
  prv_assert_pairing(NAME);
}
