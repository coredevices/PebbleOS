/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/bluetooth/gap.h>
#include <pbl/bluetooth/prf_store.h>
#include <pbl/board/partitions.h>
#include <pbl/crc/crc.h>
#include <pbl/drivers/flash.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/util/size.h>

#include <host/ble_store.h>
#include <legacy_layout.h>
#include <pbl_test.h>

// Fakes
//////////////////////////////////////////////////////////
#include <fake_spi_flash.h>

// Externs
//////////////////////////////////////////////////////////
extern uint32_t pbl_bt_prf_store__get_page(void);
extern void pbl_bt_prf_store__set_page(uint32_t page_num);

// Defines
//////////////////////////////////////////////////////////
#define SPRF_REGION_SIZE PART_SHARED_PRF_STORAGE_SIZE
#define SPRF_NUM_PAGES   (SPRF_REGION_SIZE / sizeof(SharedPRFData))

#define SPRF_PAGE_FLASH_OFFSET(idx) (PART_SHARED_PRF_STORAGE_OFFSET + (idx * sizeof(SharedPRFData)))

// Stubs
//////////////////////////////////////////////////////////
static bool s_mutex_locked;
void pbl_mutex_init(struct pbl_mutex *m) {
}

int pbl_mutex_lock_lr(struct pbl_mutex *m, pbl_timeout_t timeout, uintptr_t lr) {
  pbl_test_assert(!s_mutex_locked);
  s_mutex_locked = true;
  return 0;
}

void pbl_mutex_unlock(struct pbl_mutex *m) {
  pbl_test_assert(s_mutex_locked);
  s_mutex_locked = false;
}

static const char DEVICE_NAME[PBL_BT_DEVICE_NAME_BUFFER_SIZE] = "ABCDEFGHIJKLMNOPQRS";
static const char *PAIRING_NAME = "Blah123";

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
};

// Helpers
///////////////////////////////////////////////////////////
// A field to set and read back as a flag: the root keys, as one of two values.
static const uint8_t ROOT_KEYS_SET[PBL_BT_PRF_STORE_ROOT_KEY_NUM][PBL_BT_PRF_STORE_KEY_SIZE] = {
  {0x11},
  {0x22},
};
static const uint8_t ROOT_KEYS_CLEAR[PBL_BT_PRF_STORE_ROOT_KEY_NUM][PBL_BT_PRF_STORE_KEY_SIZE] = {
  {0x33},
  {0x44},
};

static void prv_assert_pairing(void) {
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE] = {};
  struct ble_store_value_sec peer;
  struct ble_store_value_sec our;

  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(&peer, &our, name), 0);
  pbl_test_assert_str_eq(name, DEVICE_NAME);

  pbl_test_assert_eq(ble_addr_cmp(&peer.peer_addr, &PEER.peer_addr), 0);
  pbl_test_assert_eq(peer.key_size, 16);
  pbl_test_assert_eq(peer.ltk_present, 1);
  pbl_test_assert_eq(peer.ediv, PEER.ediv);
  pbl_test_assert(peer.rand_num == PEER.rand_num);
  pbl_test_assert_mem_eq(peer.ltk, PEER.ltk, sizeof(peer.ltk));
  pbl_test_assert_eq(peer.irk_present, 1);
  pbl_test_assert_mem_eq(peer.irk, PEER.irk, sizeof(peer.irk));
  pbl_test_assert_eq(peer.csrk_present, 0);
  pbl_test_assert_eq(peer.sc, 0);
  pbl_test_assert_eq(peer.authenticated, 1);

  pbl_test_assert_eq(ble_addr_cmp(&our.peer_addr, &PEER.peer_addr), 0);
  pbl_test_assert_eq(our.key_size, 16);
  pbl_test_assert_eq(our.ltk_present, 1);
  pbl_test_assert_eq(our.ediv, OUR.ediv);
  pbl_test_assert(our.rand_num == OUR.rand_num);
  pbl_test_assert_mem_eq(our.ltk, OUR.ltk, sizeof(our.ltk));
  pbl_test_assert_eq(our.irk_present, 0);
  pbl_test_assert_eq(our.authenticated, 1);
}

static void prv_read_pairing_field(SprfBlePairingData *data) {
  pbl_flash_read(FLASH,
                 SPRF_PAGE_FLASH_OFFSET(pbl_bt_prf_store__get_page()) +
                     offsetof(SharedPRFData, ble_pairing_data),
                 (uint8_t *)data, sizeof(*data));
}

static void prv_set_field(bool set) {
  uint8_t keys[PBL_BT_PRF_STORE_ROOT_KEY_NUM][PBL_BT_PRF_STORE_KEY_SIZE];

  memcpy(keys, set ? ROOT_KEYS_SET : ROOT_KEYS_CLEAR, sizeof(keys));
  pbl_bt_prf_store_set_root_keys(keys);
}

static bool prv_get_field(void) {
  uint8_t key[PBL_BT_PRF_STORE_KEY_SIZE];

  if (pbl_bt_prf_store_get_root_key(PBL_BT_PRF_STORE_ROOT_KEY_IR, key) != 0) {
    return false;
  }

  return memcmp(&key, &ROOT_KEYS_SET[PBL_BT_PRF_STORE_ROOT_KEY_IR], sizeof(key)) == 0;
}

static void prv_fill_flash_random_data(void) {
  uint8_t *buf = pbl_malloc_check(SPRF_REGION_SIZE);
  fake_spi_flash_erase();
  memset(buf, 0x17, SPRF_REGION_SIZE);
  pbl_flash_write(FLASH, PART_SHARED_PRF_STORAGE_OFFSET, buf, SPRF_REGION_SIZE);
  pbl_free(buf);
}

static void prv_assert_mutexes_unlocked(void) {
  pbl_test_assert(!s_mutex_locked);
}

// Tests
///////////////////////////////////////////////////////////
PBL_TEST_SETUP(prf_store) {
  fake_spi_flash_init(PART_SHARED_PRF_STORAGE_OFFSET, SPRF_REGION_SIZE);
  pbl_bt_prf_store_init();
}

PBL_TEST_TEARDOWN(prf_store) {
  fake_spi_flash_cleanup();
  prv_assert_mutexes_unlocked();
}

PBL_TEST(prf_store, init_all_zeros) {
  uint8_t *flash_buf = pbl_zalloc(SPRF_REGION_SIZE);
  pbl_flash_write(FLASH, PART_SHARED_PRF_STORAGE_OFFSET, flash_buf, SPRF_REGION_SIZE);
  pbl_bt_prf_store_init();
  prv_set_field(true);
  pbl_test_assert(prv_get_field());
}

PBL_TEST(prf_store, find_first_valid_sector) {
  SharedPRFData data;

  // These are the pages that this test will place a valid header. It will write invalid pages
  // before the valid one.
  uint8_t page_idx[] = {0, 1, SPRF_NUM_PAGES / 2, SPRF_NUM_PAGES - 1};

  for (uint32_t i = 0; i < PBL_ARRAY_SIZE(page_idx); i++) {
    fake_spi_flash_erase();

    // Invalidate all entries before it to simulate logging style
    for (uint32_t j = 0; j < page_idx[i]; j++) {
      SprfMagic inv_magic = SprfMagic_InvalidatedEntry;
      pbl_flash_write(FLASH, SPRF_PAGE_FLASH_OFFSET(j), (uint8_t *)&inv_magic, sizeof(inv_magic));
    }

    // Write the valid page
    pbl_flash_read(FLASH, SPRF_PAGE_FLASH_OFFSET(page_idx[i]), (uint8_t *)&data, sizeof(data));
    data.magic = SprfMagic_ValidEntry;
    pbl_flash_write(FLASH, SPRF_PAGE_FLASH_OFFSET(page_idx[i]), (uint8_t *)&data, sizeof(data));

    // Call init and see if it found the valid page
    pbl_bt_prf_store_init();
    uint32_t desired_page_idx = page_idx[i];
    if (page_idx[i] > SPRF_MAX_NUM_PAGES_MULT(SPRF_NUM_PAGES)) {
      desired_page_idx = 0;
    }
    pbl_test_assert_eq(pbl_bt_prf_store__get_page(), desired_page_idx);
  }

  // Erase the entire region and test that it picks the first empty page
  fake_spi_flash_erase();
  pbl_bt_prf_store_init();
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 0);

  // Test that it sees all pages are invalid, rewrites everything, and picks the first empty page
  prv_fill_flash_random_data();
  pbl_bt_prf_store_init();
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 0);
}

PBL_TEST(prf_store, wipe_all) {
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, PAIRING_NAME);
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), 0);
  pbl_bt_prf_store_wipe();

  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -ENOENT);

  // The keys are gone from the flash too.
  for (uint32_t offset = 0; offset < PART_SHARED_PRF_STORAGE_SIZE; offset++) {
    uint8_t byte;

    pbl_flash_read(FLASH, PART_SHARED_PRF_STORAGE_OFFSET + offset, &byte, sizeof(byte));
    pbl_test_assert_eq(byte, 0xff);
  }
}

// What is written is what older firmware reads.
PBL_TEST(prf_store, pairing_layout) {
  static const uint8_t identity[] = {0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x02, 0x00};
  static const uint8_t no_key[16];
  SprfBlePairingData data;

  pbl_bt_prf_store_set_pairing(&PEER, &OUR, DEVICE_NAME);
  prv_read_pairing_field(&data);

  pbl_test_assert_mem_eq(data.l_ltk.data, OUR.ltk, sizeof(OUR.ltk));
  pbl_test_assert(data.l_rand == OUR.rand_num);
  pbl_test_assert_eq(data.l_ediv, OUR.ediv);
  pbl_test_assert_eq(data.r_ediv, PEER.ediv);
  pbl_test_assert_mem_eq(data.r_ltk.data, PEER.ltk, sizeof(PEER.ltk));
  pbl_test_assert(data.r_rand == PEER.rand_num);
  pbl_test_assert_mem_eq(data.irk.data, PEER.irk, sizeof(PEER.irk));
  pbl_test_assert_mem_eq(data.csrk.data, no_key, sizeof(no_key));
  pbl_test_assert_mem_eq(&data.identity_addr, identity, sizeof(identity));
  pbl_test_assert_eq(data.fields, SprfValidFields_LocalEncryptionInfoValid |
                                      SprfValidFields_RemoteEncryptionInfoValid |
                                      SprfValidFields_RemoteIdentityInfoValid);
  pbl_test_assert_eq(data.is_mitm_protection_enabled, 0);
  pbl_test_assert_eq(data.requires_address_pinning, 0);
  pbl_test_assert_eq(data.flags, SPRF_PAIRING_FLAG_AUTHENTICATED);
}

// What older firmware wrote, a CSRK and its other flags included, is read.
PBL_TEST(prf_store, pairing_layout_of_older_firmware) {
  SprfBlePairingData *data;
  struct ble_store_value_sec peer;
  SharedPRFData page;

  pbl_bt_prf_store_set_pairing(&PEER, &OUR, DEVICE_NAME);
  pbl_flash_read(FLASH, SPRF_PAGE_FLASH_OFFSET(pbl_bt_prf_store__get_page()), (uint8_t *)&page,
                 sizeof(page));

  data = &page.ble_pairing_data;
  memset(data->csrk.data, 0x5a, sizeof(data->csrk.data));
  data->fields |= SprfValidFields_RemoteSigningInfoValid;
  data->is_mitm_protection_enabled = true;
  data->crc =
      pbl_crc32(0, (const uint8_t *)data + sizeof(data->crc), sizeof(*data) - sizeof(data->crc));

  fake_spi_flash_erase();
  pbl_flash_write(FLASH, SPRF_PAGE_FLASH_OFFSET(0), (const uint8_t *)&page, sizeof(page));
  pbl_bt_prf_store_init();

  prv_assert_pairing();
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(&peer, nullptr, nullptr), 0);
  pbl_test_assert_eq(peer.csrk_present, 0);
}

PBL_TEST(prf_store, ble_pairing) {
  pbl_bt_prf_store_wipe();
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -ENOENT);

  pbl_bt_prf_store_set_pairing(&PEER, &OUR, DEVICE_NAME);
  prv_assert_pairing();

  pbl_bt_prf_store_erase_pairing();
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -ENOENT);
}

// A peer that distributed no LTK, and a watch that has none for it.
PBL_TEST(prf_store, ble_pairing_without_ltks) {
  struct ble_store_value_sec peer = PEER;
  struct ble_store_value_sec peer_out;
  struct ble_store_value_sec our_out;

  peer.ltk_present = 0;
  pbl_bt_prf_store_set_pairing(&peer, nullptr, DEVICE_NAME);

  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(&peer_out, &our_out, nullptr), 0);
  pbl_test_assert_eq(peer_out.ltk_present, 0);
  pbl_test_assert_eq(peer_out.irk_present, 1);
  pbl_test_assert_eq(our_out.ltk_present, 0);
  pbl_test_assert_eq(ble_addr_cmp(&our_out.peer_addr, &PEER.peer_addr), 0);
}

PBL_TEST(prf_store, ble_pairing_without_keys_is_ignored) {
  struct ble_store_value_sec peer = PEER;

  peer.ltk_present = 0;
  peer.irk_present = 0;
  pbl_bt_prf_store_set_pairing(&peer, nullptr, DEVICE_NAME);

  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -ENOENT);
}

PBL_TEST(prf_store, root_keys) {
  pbl_bt_prf_store_wipe();

  pbl_test_assert_eq(pbl_bt_prf_store_get_root_key(PBL_BT_PRF_STORE_ROOT_KEY_IR, nullptr), -ENOENT);
  pbl_test_assert_eq(pbl_bt_prf_store_get_root_key(PBL_BT_PRF_STORE_ROOT_KEY_ER, nullptr), -ENOENT);

  uint8_t keys[2][PBL_BT_PRF_STORE_KEY_SIZE];
  for (int i = 0; i < sizeof(keys); ++i) {
    ((uint8_t *)keys)[i] = i;
  }

  pbl_bt_prf_store_set_root_keys(keys);

  uint8_t keys_out[2][PBL_BT_PRF_STORE_KEY_SIZE];
  for (enum pbl_bt_prf_store_root_key key_type = 0; key_type < PBL_BT_PRF_STORE_ROOT_KEY_NUM;
       ++key_type) {
    pbl_test_assert_eq(pbl_bt_prf_store_get_root_key(key_type, keys_out[key_type]), 0);
    // It's a byte array inside, so memcmp should be OK to use:
    pbl_test_assert_eq(memcmp(&keys[key_type], &keys_out[key_type], sizeof(keys[0])), 0);
  }
}

PBL_TEST(prf_store, rewrite_pages_and_wrap_around) {
  bool toggle = false;

  pbl_bt_prf_store_wipe();

  // Make sure to wrap around a few times and confirm that works
  for (uint32_t iter = 0; iter < 3; iter++) {
    toggle = false;
    // Iterate through all possible pages and keep writing new data, confirm it's the right data.
    for (uint32_t i = 0; i < SPRF_NUM_PAGES; i++) {
      prv_set_field(toggle);
      pbl_test_assert_eq((bool)(prv_get_field()), (bool)(toggle));

      pbl_test_assert_eq(pbl_bt_prf_store__get_page(), i);

      toggle = !toggle;
    }
  }
}

PBL_TEST(prf_store, save_all_data_confirm_all_data_correct) {
  const bool FIELD_SET = true;

  pbl_bt_prf_store_set_pairing(&PEER, &OUR, DEVICE_NAME);
  prv_set_field(FIELD_SET);

  prv_assert_pairing();

  // Check the root keys
  pbl_test_assert_eq((bool)(prv_get_field()), (bool)(FIELD_SET));
}

PBL_TEST(prf_store, write_in_loop_confirm_data_still_intact) {
  bool FIELD_SET = true;

  pbl_bt_prf_store_set_pairing(&PEER, &OUR, DEVICE_NAME);
  prv_set_field(FIELD_SET);

  for (uint32_t i = 0; i < 50; i++) {
    FIELD_SET = !FIELD_SET;

    pbl_test_assert_eq(pbl_bt_prf_store__get_page(), i % SPRF_NUM_PAGES);
    prv_set_field(FIELD_SET);
    pbl_test_assert_eq(pbl_bt_prf_store__get_page(), (i + 1) % SPRF_NUM_PAGES);
  }

  // Check if our old information is still in tact after looping and rewriting a ton of times

  prv_assert_pairing();
}

// Sets the root keys, then corrupts their crc
PBL_TEST(prf_store, handle_corrupt_field_same) {
  bool FIELD_SET = true;
  prv_set_field(FIELD_SET);
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 0);

  SharedPRFData data;
  pbl_flash_read(FLASH, SPRF_PAGE_FLASH_OFFSET(pbl_bt_prf_store__get_page()), (uint8_t *)&data,
                 sizeof(data));
  pbl_test_assert(data.root_keys.crc != 0xFFFFFFFF);

  uint32_t new_crc = 0;
  pbl_flash_write(FLASH,
                  SPRF_PAGE_FLASH_OFFSET(pbl_bt_prf_store__get_page()) +
                      offsetof(SharedPRFData, root_keys) + offsetof(SprfRootKeys, crc),
                  (uint8_t *)&new_crc, sizeof(new_crc));

  // Confirm new CRC was written
  pbl_flash_read(FLASH, SPRF_PAGE_FLASH_OFFSET(pbl_bt_prf_store__get_page()), (uint8_t *)&data,
                 sizeof(data));
  pbl_test_assert_eq(data.root_keys.crc, new_crc);

  // Should be corrupt, so it should return false
  pbl_test_assert(!prv_get_field());
  // Should have moved to the next page
  pbl_test_assert_eq((bool)(pbl_bt_prf_store__get_page()), (bool)(1));

  // Let's do it again, but move the valid page to index NUM_PAGES - 1 so we force a wrap around
  fake_spi_flash_erase();
  pbl_bt_prf_store__set_page(SPRF_NUM_PAGES - 1);
  prv_set_field(FIELD_SET);
  pbl_flash_write(FLASH,
                  SPRF_PAGE_FLASH_OFFSET(pbl_bt_prf_store__get_page()) +
                      offsetof(SharedPRFData, root_keys) + offsetof(SprfRootKeys, crc),
                  (uint8_t *)&new_crc, sizeof(new_crc));
  // Should be corrupt, so it should return false
  pbl_test_assert(!prv_get_field());
  // Should have moved to the next page, which is ZERO since we had to wrap around.
  pbl_test_assert_eq((bool)(pbl_bt_prf_store__get_page()), (bool)(0));
}

// Sets the root keys, then corrupts the ble_pairing_data crc
// This tests that when setting a value, all fields in the struct must be valid.
PBL_TEST(prf_store, handle_corrupt_field_during_setting) {
  bool FIELD_SET = true;
  prv_set_field(FIELD_SET);
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 0);

  SharedPRFData data;
  pbl_flash_read(FLASH, SPRF_PAGE_FLASH_OFFSET(pbl_bt_prf_store__get_page()), (uint8_t *)&data,
                 sizeof(data));
  pbl_test_assert(data.root_keys.crc != 0xFFFFFFFF);

  uint32_t new_crc = 0;
  pbl_flash_write(FLASH,
                  SPRF_PAGE_FLASH_OFFSET(pbl_bt_prf_store__get_page()) +
                      offsetof(SharedPRFData, ble_pairing_data) + offsetof(SprfBlePairingData, crc),
                  (uint8_t *)&new_crc, sizeof(new_crc));

  // Confirm new CRC was written
  pbl_flash_read(FLASH, SPRF_PAGE_FLASH_OFFSET(pbl_bt_prf_store__get_page()), (uint8_t *)&data,
                 sizeof(data));
  pbl_test_assert_eq(data.ble_pairing_data.crc, new_crc);

  // Should be corrupt, so after a 'set', the page number should increment even though we are
  // setting the same value
  prv_set_field(true);
  // Should have moved to the next page
  pbl_test_assert_eq((bool)(pbl_bt_prf_store__get_page()), (bool)(1));
}

// Test that when we write the ble_data and the ble_name separately, a page rewrite isn't triggered
PBL_TEST(prf_store, read_error_is_not_missing_data) {
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, DEVICE_NAME);
  prv_set_field(true);

  fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_READ, 0U, UINT32_MAX, -EIO);
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -EIO);
  pbl_test_assert_eq(pbl_bt_prf_store_get_root_key(PBL_BT_PRF_STORE_ROOT_KEY_IR, nullptr), -EIO);
  pbl_test_assert_eq(pbl_bt_prf_store_set_pairing_name("Other"), -EIO);
  pbl_test_assert_eq(pbl_bt_prf_store_erase_pairing(), -EIO);

  // Nor does a boot take the region for an empty one
  pbl_bt_prf_store_init();
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -EIO);
  fake_spi_flash_set_failure(0U, 0U, 0U, 0);

  prv_assert_pairing();
  pbl_test_assert(prv_get_field());
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 0);
}

PBL_TEST(prf_store, failed_compaction_keeps_the_page) {
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, DEVICE_NAME);
  for (bool set = true; pbl_bt_prf_store__get_page() <= SPRF_MAX_NUM_PAGES_MULT(SPRF_NUM_PAGES);
       set = !set) {
    prv_set_field(set);
  }
  const uint32_t page = pbl_bt_prf_store__get_page();

  fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_ERASE, 0U, UINT32_MAX, -EIO);
  pbl_bt_prf_store_init();
  fake_spi_flash_set_failure(0U, 0U, 0U, 0);

  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), page);
  prv_assert_pairing();

  // The next boot does it
  pbl_bt_prf_store_init();
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 0);
  prv_assert_pairing();
}

PBL_TEST(prf_store, failed_erase_of_a_full_region_keeps_the_page) {
  bool set = true;

  pbl_bt_prf_store_set_pairing(&PEER, &OUR, DEVICE_NAME);
  for (; pbl_bt_prf_store__get_page() < SPRF_NUM_PAGES - 1; set = !set) {
    prv_set_field(set);
  }

  fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_ERASE, 0U, UINT32_MAX, -EIO);
  pbl_test_assert_eq(pbl_bt_prf_store_erase_pairing(), -EIO);
  fake_spi_flash_set_failure(0U, 0U, 0U, 0);

  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), SPRF_NUM_PAGES - 1);
  prv_assert_pairing();
  pbl_test_assert_eq(prv_get_field(), !set);

  pbl_test_assert_eq(pbl_bt_prf_store_erase_pairing(), 0);
  pbl_test_assert(pbl_bt_prf_store__get_page() < SPRF_NUM_PAGES - 1);
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -ENOENT);
  pbl_test_assert_eq(prv_get_field(), !set);
}

PBL_TEST(prf_store, failed_wipe_keeps_the_page) {
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, DEVICE_NAME);
  prv_set_field(true);
  prv_set_field(false);
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 1);

  fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_ERASE, 0U, UINT32_MAX, -EIO);
  pbl_test_assert_eq(pbl_bt_prf_store_wipe(), -EIO);
  fake_spi_flash_set_failure(0U, 0U, 0U, 0);

  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 1);
  prv_assert_pairing();
}

PBL_TEST(prf_store, write_ble_data_and_ble_name_separately) {
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, nullptr);
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, DEVICE_NAME);
  // confirm we wrote to the same "Page"
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 0);
}

// Test that a pairing stored without a name keeps the name of the same peer only
PBL_TEST(prf_store, name_of_another_peer_is_dropped) {
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE] = {};
  struct ble_store_value_sec other = PEER;

  pbl_bt_prf_store_set_pairing(&PEER, &OUR, DEVICE_NAME);
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, nullptr);
  prv_assert_pairing();

  other.peer_addr.val[0] ^= 0xff;
  pbl_bt_prf_store_set_pairing(&other, nullptr, nullptr);
  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, name), 0);
  pbl_test_assert_str_eq(name, "");
}

// Test that when deleting the ble_data, both the data and name are deleted.
// Test that when rewriting the ble_data, the same page is used (since they were previously
// marked with 0xFF's
PBL_TEST(prf_store, write_ble_data_name_delete_rewrite) {
  pbl_bt_prf_store_set_pairing(&PEER, &OUR, DEVICE_NAME);
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 0);
  pbl_bt_prf_store_erase_pairing();
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 2);

  pbl_test_assert_eq(pbl_bt_prf_store_get_pairing(nullptr, nullptr, nullptr), -ENOENT);

  pbl_bt_prf_store_set_pairing(&PEER, &OUR, DEVICE_NAME);
  // It should detect the fields were already blank in the current page so the index should not
  // increment
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 2);
}

// Test that if we try to write the same data, the system does not force a rewrite of the page
PBL_TEST(prf_store, write_repeated_data_same_page) {
  prv_set_field(false);
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 0);
  prv_set_field(false);
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 0);
  prv_set_field(true);
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 1);
  prv_set_field(true);
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 1);
  prv_set_field(false);
  pbl_test_assert_eq(pbl_bt_prf_store__get_page(), 2);
}
