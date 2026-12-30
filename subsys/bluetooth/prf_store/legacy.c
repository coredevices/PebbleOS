/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "legacy_layout.h"

#include <errno.h>
#include <string.h>

#include <pbl/bluetooth/gap.h>
#include <pbl/bluetooth/prf_store.h>
#include <pbl/board/partitions.h>
#include <pbl/crc/crc.h>
#include <pbl/drivers/flash.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/logging/logging.h>

#include <host/ble_store.h>

PBL_LOG_MODULE_DEFINE(bt_prf_store, CONFIG_BT_PRF_STORE_LOG_LEVEL);

#define KEY_SIZE 16

static_assert(SPRF_NAME_SIZE == PBL_BT_DEVICE_NAME_BUFFER_SIZE);
static_assert(SPRF_NUM_ROOT_KEYS == PBL_BT_PRF_STORE_ROOT_KEY_NUM);
static_assert(sizeof(struct sprf_key) == PBL_BT_PRF_STORE_KEY_SIZE);

#define SPRF_NUM_PAGES (PART_SHARED_PRF_STORAGE_SIZE / sizeof(SharedPRFData))

#define SPRF_PAGE_FLASH_ADDR(idx) (PART_SHARED_PRF_STORAGE_OFFSET + (idx * sizeof(SharedPRFData)))
// CRC Unwritten state and size
#define SPRF_UNWRITTEN_CRC ((uint32_t)0xFFFFFFFF)
#define SPRF_CRC_SIZE      (sizeof(uint32_t))

// Accessors to a fields data and size. Basically skips over the CRC for the field.
#define SPRF_FIELD_DATA(f)       (((uint8_t *)f) + SPRF_CRC_SIZE)
#define SPRF_FIELD_DATA_SIZE(sz) (sz - SPRF_CRC_SIZE)

// Accessors for the CRC of a field
// A field always has the CRC as the first element, and the CRC is 4 bytes long
#define FIELD_CRC_FROM_FIELD(f) (*(uint32_t *)f)
// 'DATA', or 'd', is SharedPRFData struct. Offset, or 'off', is the offset of the field from the
// data struct.
#define FIELD_CRC_FROM_DATA(d, off) *((uint32_t *)(((uint8_t *)d) + off))

// Tests if a bit is set in the flags variable
#define SPRF_FLAG_IS_SET(flags, bit) (flags & bit)
// Returns a bit in the correct place
#define SPRF_FLAG_GET_BIT(b, bit) ((b) ? bit : 0)

#define SPRF_CUR_VERSION 0x02

// Keeps track of the current page within the region that the valid (or empty) page is
static uint32_t s_valid_page_idx;
static PBL_MUTEX_DEFINE(s_sprf_mutex);

//
// Helper functions
//

// The first error of the flash since the lock was taken: what a setter returns.
static int s_flash_err;

static int prv_init_locked(void);

// Fails, without the lock, while no page could be found
static int prv_lock(void) {
  int ret;

  pbl_mutex_lock(&s_sprf_mutex, PBL_FOREVER);
  s_flash_err = 0;

  if (s_valid_page_idx == SPRF_PAGE_IDX_INVALID) {
    ret = prv_init_locked();
    if (ret != 0) {
      pbl_mutex_unlock(&s_sprf_mutex);
      return ret;
    }
  }

  return 0;
}

static int prv_unlock(void) {
  const int err = s_flash_err;

  pbl_mutex_unlock(&s_sprf_mutex);

  return err;
}

static int prv_flash_result(int ret) {
  if (ret != 0 && s_flash_err == 0) {
    s_flash_err = ret;
  }

  return ret;
}

static int prv_flash_read(uint32_t addr, void *buf, size_t len) {
  return prv_flash_result(pbl_flash_read(FLASH, addr, buf, len));
}

static int prv_flash_write(uint32_t addr, const void *buf, size_t len) {
  return prv_flash_result(pbl_flash_write(FLASH, addr, buf, len));
}

static int prv_flash_erase(void) {
  return prv_flash_result(
      pbl_flash_partition_erase(PART_SHARED_PRF_STORAGE, 0U, PART_SHARED_PRF_STORAGE_SIZE));
}

static bool prv_buffer_empty(const uint8_t *buf, size_t num_bytes) {
  for (uint32_t i = 0; i < num_bytes; i++) {
    if (buf[i] != 0xFF) {
      return false;
    }
  }
  return true;
}

static uint32_t prv_current_page_flash_addr(void) {
  return SPRF_PAGE_FLASH_ADDR(s_valid_page_idx);
}

static int prv_get_magic_for_page(uint32_t page, SprfMagic *magic) {
  return prv_flash_read(SPRF_PAGE_FLASH_ADDR(page), magic, sizeof(*magic));
}

//
// Struct validators
//

//! Pass a field (starting at address of CRC) and a field size. Return whether the field is valid.
//! A valid struct means that:
//    1. The field has not been written to (both CRC and field data are blank)
//    2. The CRC and the written data match
static bool prv_field_valid(const uint8_t *field, size_t field_size) {
  const bool empty = prv_buffer_empty(field, field_size);
  if (empty) {
    return true;
  }

  const uint32_t field_crc = *(uint32_t *)field;
  const bool valid_crc =
      (field_crc == pbl_crc32(0, SPRF_FIELD_DATA(field), SPRF_FIELD_DATA_SIZE(field_size)));
  return valid_crc;
}

//! Return whether the entire SharedPRFData given as an argument is valid.
//! It checks:
//!   1. That the struct header is either ValidEntry or UnpopulatedEntry.
//!   2. If the struct is an UnpopulatedEntry, it ensures the struct is entirely empty
//!   3. If the struct is *not* an UnpopulatedEntry, it ensures that each field is either empty
//!      or written with a valid CRC.
static bool prv_valid_struct(SharedPRFData *data) {
  if (data->magic == SprfMagic_UnpopulatedEntry &&
      prv_buffer_empty((uint8_t *)data, sizeof(*data))) {
    return true;
  }

  if (data->magic == SprfMagic_ValidEntry &&
      (prv_field_valid((uint8_t *)&data->root_keys, sizeof(data->root_keys)) &&
       prv_field_valid((uint8_t *)&data->ble_pairing_data, sizeof(data->ble_pairing_data)) &&
       prv_field_valid((uint8_t *)&data->ble_pairing_name, sizeof(data->ble_pairing_name)) &&
       prv_field_valid((uint8_t *)&data->pinned_address, sizeof(data->pinned_address)) &&
       prv_field_valid((uint8_t *)&data->local_name, sizeof(data->local_name)) &&
       prv_field_valid((uint8_t *)&data->getting_started, sizeof(data->getting_started)))) {
    return true;
  }

  return false;
}

// Stored struct setters

static int prv_write_to_current_page(SharedPRFData *data, bool write_metadata) {
  if (data == nullptr) {
    return 0;
  }

  if (write_metadata) {
    data->magic = SprfMagic_ValidEntry;
    data->version = SPRF_CUR_VERSION;
  }

  return prv_flash_write(prv_current_page_flash_addr(), data, sizeof(*data));
}

static int prv_erase_region_and_save(SharedPRFData *data) {
  int ret;

  // The page in use stays the one in use if the region could not be erased
  ret = prv_flash_erase();
  if (ret != 0) {
    return ret;
  }

  s_valid_page_idx = 0;

  return prv_write_to_current_page(data, false);
}

static int prv_invalidate_current_page(void) {
  const uint32_t next_page_idx = s_valid_page_idx + 1U;
  SprfMagic magic;
  int ret;

  PBL_LOG_DBG("Invalidating current page: #%" PRIu32, s_valid_page_idx);
  // First, check if the page is Unpopulated
  ret = prv_get_magic_for_page(s_valid_page_idx, &magic);
  if (ret != 0) {
    return ret;
  }
  if (magic == SprfMagic_UnpopulatedEntry) {
    // This page is already Unpopulated. No need for invalidating
    return 0;
  }

  // Sanity check to make sure that the page we are moving to is actually empty.
  if (next_page_idx < SPRF_NUM_PAGES) {
    ret = prv_get_magic_for_page(next_page_idx, &magic);
    if (ret != 0) {
      return ret;
    }
  }

  if ((next_page_idx >= SPRF_NUM_PAGES) || (magic != SprfMagic_UnpopulatedEntry)) {
    PBL_LOG_WRN("Ran out of pages or found corrupted next page, erasing region");
    // NOTE: This should not happen often. On boot, we delete and rewrite the region if >75% of
    // regions are filled. In the worst case, this will happen if the user pair/repairs
    // NUM_REGIONS * .25 times without rebooting in between. (e.g. 16 pages.
    // We boot up on sector 12. User pairs 4 times, we now want to access page 16,
    // that is past our region, we need to clean up.
    //
    // We've run out of blank pages. Delete the entire region and roll around to the front.
    // This will take some time.
    return prv_erase_region_and_save(nullptr);
  }

  // Invalidate current page
  SprfMagic new_magic = SprfMagic_InvalidatedEntry;
  ret = prv_flash_write(prv_current_page_flash_addr(), &new_magic, sizeof(SprfMagic));
  if (ret != 0) {
    return ret;
  }
  s_valid_page_idx = next_page_idx;

  return 0;
}

//
// SharedPRFData allocators, deallocators, and getters
//

static int prv_fetch_struct(SharedPRFData *data_out) {
  int ret;

  // A page that could not be read is not corrupted
  ret = prv_flash_read(prv_current_page_flash_addr(), data_out, sizeof(*data_out));
  if (ret != 0) {
    return ret;
  }

  if (!prv_valid_struct(data_out)) {
    PBL_LOG_WRN("Shared PRF Storage sector # %" PRIu32
                " is corrupted. Invalidating"
                " and starting a new one",
                s_valid_page_idx);
    memset(data_out, 0xFF, sizeof(*data_out));
    return prv_invalidate_current_page();
  }

  return 0;
}

static SharedPRFData *prv_alloc_and_fetch_struct(void) {
  SharedPRFData *data = pbl_zalloc_check(sizeof(SharedPRFData));

  if (prv_fetch_struct(data) != 0) {
    pbl_free(data);
    return nullptr;
  }

  return data;
}

static void prv_dealloc_struct(SharedPRFData *data) {
  pbl_free(data);
}

static void prv_persist_field(uint8_t *field, size_t offset, size_t field_size, bool calc_crc) {
  SharedPRFData *data = prv_alloc_and_fetch_struct();

  if (data == nullptr) {
    return;
  }

  const size_t field_data_size = SPRF_FIELD_DATA_SIZE(field_size);
  const uint32_t old_crc = FIELD_CRC_FROM_DATA(data, offset);
  const uint32_t new_crc =
      (calc_crc) ? pbl_crc32(0, SPRF_FIELD_DATA(field), field_data_size) : SPRF_UNWRITTEN_CRC;
  const bool same_data =
      (0 == memcmp(SPRF_FIELD_DATA(field), SPRF_FIELD_DATA(((uint8_t *)data) + offset),
                   field_data_size));

  if (data->magic == SprfMagic_UnpopulatedEntry) {
    // Struct that is written is currently unpopulated. Set it up and write
    // the struct's Magic and Version
    if (prv_write_to_current_page(data, true) != 0) {
      goto cleanup;
    }
  } else if ((old_crc == new_crc) && same_data) {
    // We are trying to write the same data, ignore the write
    goto cleanup;
  } else if (old_crc != SPRF_UNWRITTEN_CRC) {
    // We are writing different data. Clear the field, write the struct again, and later write
    // the new data in the empty field
    memset(((uint8_t *)data) + offset, 0xFF, field_size);
    if (prv_invalidate_current_page() != 0 || prv_write_to_current_page(data, true) != 0) {
      goto cleanup;
    }
  }

  PBL_LOG_DBG("Overwriting SPRF field at offset %d, size %d", (int)offset, (int)field_size);

  // write the crc first so it's easier to detect a non empty field (we can just read if the CRC is
  // not 0xFFFFFFFF instead of comparing all bytes.

  *(uint32_t *)field = new_crc;
  (void)prv_flash_write(prv_current_page_flash_addr() + offset, field, field_size);

cleanup:
  prv_dealloc_struct(data);
}

static void prv_erase_field(size_t offset, size_t field_size) {
  SharedPRFData *data = prv_alloc_and_fetch_struct();

  if (data == nullptr) {
    return;
  }

  uint8_t *field_ptr = ((uint8_t *)data) + offset;
  memset(field_ptr, 0xFF, field_size);
  prv_persist_field(field_ptr, offset, field_size, false);
  prv_dealloc_struct(data);
}

// -ENOENT if the field holds nothing
static int prv_fetch_field(uint8_t *field_out, size_t offset, size_t field_size) {
  int ret;

  ret = prv_flash_read(prv_current_page_flash_addr() + offset, field_out, field_size);
  if (ret != 0) {
    return ret;
  }
  if (!prv_field_valid(field_out, field_size)) {
    // If corrupted field, delete entire page
    PBL_LOG_WRN("Shared PRF Storage sector # %" PRIu32
                " is corrupted. Invalidating"
                " and starting a new one",
                s_valid_page_idx);
    ret = prv_invalidate_current_page();
    if (ret != 0) {
      return ret;
    }
    return -ENOENT;
  }

  uint32_t written_crc = FIELD_CRC_FROM_FIELD(field_out);
  if (written_crc == SPRF_UNWRITTEN_CRC) {
    return -ENOENT;
  }

  return 0;
}

#define SPRF_PERSIST_FIELD(data, name) \
  prv_persist_field((uint8_t *)&data, offsetof(SharedPRFData, name), sizeof(data), true)
#define SPRF_ERASE_FIELD(name) \
  prv_erase_field(offsetof(SharedPRFData, name), sizeof(((SharedPRFData *)0)->name))
#define SPRF_FETCH_FIELD(data, name) \
  prv_fetch_field((uint8_t *)&data, offsetof(SharedPRFData, name), sizeof(data))

//!
//! SharedPRFStorage API
//!

//! Scans through the shared PRF flash region and finds the valid entry.
//! (Should only ever be one!) If we are > 75% through the shared PRF region,
//! erase the sector and re-write the info at offset 0. We want to make the chance
//! of blocking on an erase ~0, by doing this prep on init.
//! A page that cannot be read, or a region without a page that cannot be erased, leaves the store
//! without a page, retried on the next access.
static int prv_init_locked(void) {
  uint32_t page_idx = SPRF_PAGE_IDX_INVALID;
  int ret;

  s_valid_page_idx = SPRF_PAGE_IDX_INVALID;

  SharedPRFData data = {};
  SprfMagic page_magic = 0;

  for (uint32_t i = 0; i < SPRF_NUM_PAGES; i++) {
    ret = prv_get_magic_for_page(i, &page_magic);
    if (ret != 0) {
      return ret;
    }
    // Check the magic to see if we need to investigate further and read the entire contents.
    if (page_magic == SprfMagic_ValidEntry || page_magic == SprfMagic_UnpopulatedEntry) {
      ret = prv_flash_read(SPRF_PAGE_FLASH_ADDR(i), &data, sizeof(data));
      if (ret != 0) {
        return ret;
      }
      if (prv_valid_struct(&data)) {
        page_idx = i;
        break;
      }
    }
  }

  if (page_idx == SPRF_PAGE_IDX_INVALID) {
    return prv_erase_region_and_save(nullptr);
  }

  s_valid_page_idx = page_idx;

  // Keep a write offset, this won't work when we try to roll over to the other 25% of the sectors
  if (page_idx > (SPRF_MAX_NUM_PAGES_MULT(SPRF_NUM_PAGES))) {
    ret = prv_erase_region_and_save(&data);
    if (ret != 0) {
      PBL_LOG_WRN("Could not move the PRF store to its first page: %d", ret);
    }
  }

  return 0;
}

void pbl_bt_prf_store_init(void) {
  int ret;

  pbl_mutex_lock(&s_sprf_mutex, PBL_FOREVER);
  s_flash_err = 0;
  ret = prv_init_locked();
  pbl_mutex_unlock(&s_sprf_mutex);

  if (ret != 0) {
    PBL_LOG_ERR("Could not load the PRF store: %d", ret);
  }
}

int pbl_bt_prf_store_wipe(void) {
  int ret;

  // A wipe needs no page: it starts the region over
  pbl_mutex_lock(&s_sprf_mutex, PBL_FOREVER);
  // Invalidating the page would leave the keys in flash.
  ret = prv_erase_region_and_save(nullptr);
  pbl_mutex_unlock(&s_sprf_mutex);

  return ret;
}

//!
//! BLE Root Key APIs
//!

int pbl_bt_prf_store_get_root_key(enum pbl_bt_prf_store_root_key key_type,
                                  uint8_t key_out[PBL_BT_PRF_STORE_KEY_SIZE]) {
  const struct sprf_key nil_key = {};
  SprfRootKeys data;
  int ret;

  ret = prv_lock();
  if (ret != 0) {
    return ret;
  }

  ret = SPRF_FETCH_FIELD(data, root_keys);
  (void)prv_unlock();
  if (ret != 0) {
    return ret;
  }

  if (0 == memcmp(&nil_key, &data.keys[key_type], sizeof(nil_key))) {
    return -ENOENT;
  }

  if (key_out) {
    memcpy(key_out, &data.keys[key_type], PBL_BT_PRF_STORE_KEY_SIZE);
  }

  return 0;
}

int pbl_bt_prf_store_set_root_keys(uint8_t keys_in[][PBL_BT_PRF_STORE_KEY_SIZE]) {
  int ret;

  ret = prv_lock();
  if (ret != 0) {
    return ret;
  }
  {
    SprfRootKeys data = {};
    if (keys_in) {
      memcpy(&data.keys, keys_in, sizeof(data.keys));
    }
    SPRF_PERSIST_FIELD(data, root_keys);
  }
  return prv_unlock();
}

//!
//! BLE Pairing Data APIs
//!

static void prv_fill_sec(struct ble_store_value_sec *sec, const SprfBlePairingData *data) {
  memset(sec, 0, sizeof(*sec));
  sec->peer_addr.type =
      (data->identity_flags & SPRF_IDENTITY_FLAG_RANDOM) != 0U ? BLE_ADDR_RANDOM : BLE_ADDR_PUBLIC;
  memcpy(sec->peer_addr.val, data->identity_addr.octets, sizeof(sec->peer_addr.val));
  sec->key_size = KEY_SIZE;
  sec->sc = (data->flags & SPRF_PAIRING_FLAG_SECURE_CONNECTIONS) != 0U;
  sec->authenticated = (data->flags & SPRF_PAIRING_FLAG_AUTHENTICATED) != 0U;
}

int pbl_bt_prf_store_get_pairing(struct ble_store_value_sec *peer, struct ble_store_value_sec *our,
                                 char *name) {
  SprfBlePairingName name_data = {};
  SprfBlePairingData data;
  int name_ret = -ENOENT;
  int ret;

  ret = prv_lock();
  if (ret != 0) {
    return ret;
  }

  ret = SPRF_FETCH_FIELD(data, ble_pairing_data);
  if (ret == 0 && data.fields && name) {
    name_ret = SPRF_FETCH_FIELD(name_data, ble_pairing_name);
  }
  (void)prv_unlock();
  if (ret != 0) {
    return ret;
  }

  if (!data.fields) {
    // The pairing stored is empty
    return -ENOENT;
  }

  if (name_ret != 0 && name_ret != -ENOENT) {
    return name_ret;
  }

  if (peer) {
    prv_fill_sec(peer, &data);
    if (SPRF_FLAG_IS_SET(data.fields, SprfValidFields_RemoteEncryptionInfoValid)) {
      peer->ediv = data.r_ediv;
      peer->rand_num = data.r_rand;
      peer->ltk_present = 1;
      memcpy(peer->ltk, data.r_ltk.data, KEY_SIZE);
    }
    if (SPRF_FLAG_IS_SET(data.fields, SprfValidFields_RemoteIdentityInfoValid)) {
      peer->irk_present = 1;
      memcpy(peer->irk, data.irk.data, KEY_SIZE);
    }
  }

  if (our) {
    prv_fill_sec(our, &data);
    if (SPRF_FLAG_IS_SET(data.fields, SprfValidFields_LocalEncryptionInfoValid)) {
      our->ediv = data.l_ediv;
      our->rand_num = data.l_rand;
      our->ltk_present = 1;
      memcpy(our->ltk, data.l_ltk.data, KEY_SIZE);
    }
  }

  if (name) {
    if (name_ret == 0) {
      strncpy(name, name_data.name, SPRF_NAME_SIZE);
    } else {
      name[0] = '\0';
    }
  }

  return 0;
}

int pbl_bt_prf_store_set_pairing(const struct ble_store_value_sec *peer,
                                 const struct ble_store_value_sec *our, const char *name) {
  const bool has_our_ltk = (our != nullptr) && our->ltk_present;

  if (!peer || !(peer->ltk_present || peer->irk_present || has_our_ltk)) {
    PBL_LOG_WRN("PRF Storage: Attempting to store an NULL or empty pairing info");
    return -EINVAL;
  }

  int ret;

  ret = prv_lock();
  if (ret != 0) {
    return ret;
  }
  {
    SprfBlePairingData data = {
      .identity_flags = peer->peer_addr.type == BLE_ADDR_RANDOM ? SPRF_IDENTITY_FLAG_RANDOM : 0U,
      .flags = (peer->sc ? SPRF_PAIRING_FLAG_SECURE_CONNECTIONS : 0U) |
               (peer->authenticated ? SPRF_PAIRING_FLAG_AUTHENTICATED : 0U),
      .fields = SPRF_FLAG_GET_BIT(has_our_ltk, SprfValidFields_LocalEncryptionInfoValid) |
                SPRF_FLAG_GET_BIT(peer->ltk_present, SprfValidFields_RemoteEncryptionInfoValid) |
                SPRF_FLAG_GET_BIT(peer->irk_present, SprfValidFields_RemoteIdentityInfoValid),
    };

    memcpy(data.identity_addr.octets, peer->peer_addr.val, sizeof(data.identity_addr.octets));

    if (has_our_ltk) {
      data.l_ediv = our->ediv;
      data.l_rand = our->rand_num;
      memcpy(data.l_ltk.data, our->ltk, KEY_SIZE);
    }
    if (peer->ltk_present) {
      data.r_ediv = peer->ediv;
      data.r_rand = peer->rand_num;
      memcpy(data.r_ltk.data, peer->ltk, KEY_SIZE);
    }
    if (peer->irk_present) {
      memcpy(data.irk.data, peer->irk, KEY_SIZE);
    }

    // The name there is another peer's.
    SprfBlePairingData stored;
    ret = SPRF_FETCH_FIELD(stored, ble_pairing_data);
    if (ret != 0 && ret != -ENOENT) {
      (void)prv_unlock();
      return ret;
    }
    if (ret == 0 && stored.fields &&
        (((stored.identity_flags ^ data.identity_flags) & SPRF_IDENTITY_FLAG_RANDOM) != 0U ||
         memcmp(stored.identity_addr.octets, data.identity_addr.octets,
                sizeof(stored.identity_addr.octets)) != 0)) {
      SPRF_ERASE_FIELD(ble_pairing_name);
    }

    SPRF_PERSIST_FIELD(data, ble_pairing_data);

    if (name) {
      // only persist name if one is actually included
      SprfBlePairingName name_data = {};
      strncpy(name_data.name, name, sizeof(name_data.name));
      SPRF_PERSIST_FIELD(name_data, ble_pairing_name);
    }
  }
  return prv_unlock();
}

int pbl_bt_prf_store_set_pairing_name(const char *name) {
  int ret;

  ret = prv_lock();
  if (ret != 0) {
    return ret;
  }
  {
    SprfBlePairingData data;
    SprfBlePairingName name_data = {};

    if (SPRF_FETCH_FIELD(data, ble_pairing_data) == 0 && data.fields) {
      strncpy(name_data.name, name, sizeof(name_data.name));
      SPRF_PERSIST_FIELD(name_data, ble_pairing_name);
    }
  }
  return prv_unlock();
}

int pbl_bt_prf_store_erase_pairing(void) {
  int ret;

  ret = prv_lock();
  if (ret != 0) {
    return ret;
  }
  {
    SPRF_ERASE_FIELD(ble_pairing_data);
    SPRF_ERASE_FIELD(ble_pairing_name);
  }
  return prv_unlock();
}

//!
//! Unit test functions
//!

uint16_t pbl_bt_prf_store__get_page(void) {
  return s_valid_page_idx;
}

void pbl_bt_prf_store__set_page(uint32_t page_num) {
  s_valid_page_idx = page_num;
}
