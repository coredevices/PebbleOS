/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/bluetooth/addr.h>
#include <pbl/bluetooth/gap.h>

#include <host/ble_hs.h>
#include <pbl_test.h>
#include <pebble/services/bluetooth/local_id.h>

// Fake host identity
////////////////////////////////////////////////////////////////

static const uint8_t s_identity[6] = {0x34, 0x12, 0xcd, 0xab, 0x01, 0xc0};
static bool s_infer_fails;
static bool s_copy_fails;

int ble_hs_id_infer_auto(int privacy, uint8_t *out_addr_type) {
  if (s_infer_fails) {
    return BLE_HS_ENOADDR;
  }
  *out_addr_type = BLE_OWN_ADDR_RANDOM;
  return 0;
}

int ble_hs_id_copy_addr(uint8_t id_addr_type, uint8_t *out_id_addr, int *out_is_nrpa) {
  pbl_test_assert_eq(id_addr_type, BLE_OWN_ADDR_RANDOM);
  if (s_copy_fails) {
    return BLE_HS_ENOADDR;
  }
  memcpy(out_id_addr, s_identity, sizeof(s_identity));
  return 0;
}

// Fake GAP names
////////////////////////////////////////////////////////////////

static char s_le_name[64];
static char s_br_name[64];
static int s_le_ret;
static int s_br_ret;

int ble_svc_gap_device_name_set(const char *name) {
  strncpy(s_le_name, name, sizeof(s_le_name) - 1);
  return s_le_ret;
}

int ble_br_gap_set_name(const char *name) {
  strncpy(s_br_name, name, sizeof(s_br_name) - 1);
  return s_br_ret;
}

PBL_TEST_SETUP(bt_local_id) {
  s_infer_fails = false;
  s_copy_fails = false;
  s_le_ret = 0;
  s_br_ret = 0;
  memset(s_le_name, 0, sizeof(s_le_name));
  memset(s_br_name, 0, sizeof(s_br_name));
}

// The name is kept across tests: this one is named to run first, before any name is set.
PBL_TEST(bt_local_id, a_default_name_from_the_address) {
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];
  uint8_t addr[6];

  bt_local_id_handle_start();

  bt_local_id_copy_device_name(name);
  pbl_test_assert_str_eq(name, "Pebble 1234");
  // Both transports go by it.
  pbl_test_assert_str_eq(s_le_name, "Pebble 1234");
  pbl_test_assert_str_eq(s_br_name, "Pebble 1234");

  bt_local_id_copy_address(addr);
  pbl_test_assert_mem_eq(addr, s_identity, sizeof(addr));
}

PBL_TEST(bt_local_id, address_string_is_most_significant_first) {
  char str[PBL_BT_ADDR_FMT_BUFFER_SIZE];

  bt_local_id_handle_start();
  bt_local_id_copy_address_string(str);
  pbl_test_assert_str_eq(str, "C0:01:AB:CD:12:34");
}

PBL_TEST(bt_local_id, set_device_name) {
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];

  bt_local_id_set_device_name("Wrist");
  bt_local_id_copy_device_name(name);
  pbl_test_assert_str_eq(name, "Wrist");
  pbl_test_assert_str_eq(s_le_name, "Wrist");
  pbl_test_assert_str_eq(s_br_name, "Wrist");

  // A restart of the stack keeps it.
  memset(s_le_name, 0, sizeof(s_le_name));
  memset(s_br_name, 0, sizeof(s_br_name));
  bt_local_id_handle_start();
  pbl_test_assert_str_eq(s_le_name, "Wrist");
  pbl_test_assert_str_eq(s_br_name, "Wrist");
}

PBL_TEST(bt_local_id, long_names_are_cut) {
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];

  bt_local_id_set_device_name("A name far too long for the buffer");
  bt_local_id_copy_device_name(name);
  pbl_test_assert_eq(strlen(name), PBL_BT_DEVICE_NAME_BUFFER_SIZE - 1);
  pbl_test_assert(strncmp(name, "A name far too long", PBL_BT_DEVICE_NAME_BUFFER_SIZE - 1) == 0);
  pbl_test_assert_str_eq(s_le_name, name);
}

PBL_TEST(bt_local_id, a_name_the_stack_refuses_is_kept) {
  char name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];

  s_le_ret = BLE_HS_EINVAL;
  s_br_ret = BLE_HS_EINVAL;
  bt_local_id_set_device_name("Refused");

  // Both are still tried.
  pbl_test_assert_str_eq(s_le_name, "Refused");
  pbl_test_assert_str_eq(s_br_name, "Refused");
  bt_local_id_copy_device_name(name);
  pbl_test_assert_str_eq(name, "Refused");
}

PBL_TEST(bt_local_id, no_identity_keeps_the_last_address) {
  uint8_t addr[6];

  s_infer_fails = true;
  bt_local_id_handle_start();
  bt_local_id_copy_address(addr);
  pbl_test_assert_mem_eq(addr, s_identity, sizeof(addr));

  s_infer_fails = false;
  s_copy_fails = true;
  bt_local_id_handle_start();
  bt_local_id_copy_address(addr);
  pbl_test_assert_mem_eq(addr, s_identity, sizeof(addr));
}
