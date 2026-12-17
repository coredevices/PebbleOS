/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/bluetooth/adv.h>
#include <pbl/bluetooth/gap.h>
#include <pbl/bluetooth/pps.h>

#include <host/ble_gap.h>
#include <host/ble_hs.h>
#include <pbl_test.h>
#include <pebble/services/bluetooth/advertising.h>
#include <pebble/services/bluetooth/local_id.h>
#include <pebble/services/mfg_info.h>
#include <pebble/services/mfg_serials.h>
#include <pebble/system/version.h>

const FirmwareMetadata TINTIN_METADATA = {
  .hw_platform = 0x42,
};

const char *mfg_get_serial_number(void) {
  return "Q123456789AB";
}

WatchInfoColor mfg_info_get_watch_color(void) {
  return WATCH_INFO_COLOR_PINK;
}

static char s_device_name[PBL_BT_DEVICE_NAME_BUFFER_SIZE];

void bt_local_id_copy_device_name(char name_out[PBL_BT_DEVICE_NAME_BUFFER_SIZE]) {
  memcpy(name_out, s_device_name, PBL_BT_DEVICE_NAME_BUFFER_SIZE);
}

// Advertising engine
////////////////////////////////////////////////////////////////

static const struct pbl_bt_adv_config *s_config;
static int s_stop_count;
static struct pbl_bt_adv *s_enabled_adv;
static uint16_t s_enabled_secs;
static struct pbl_bt_adv *s_disabled_adv;

void pbl_bt_adv_start(const struct pbl_bt_adv_config *config) {
  s_config = config;
}

void pbl_bt_adv_stop(void) {
  s_stop_count++;
}

void pbl_bt_adv_enable(struct pbl_bt_adv *adv, uint16_t short_secs) {
  s_enabled_adv = adv;
  s_enabled_secs = short_secs;
}

void pbl_bt_adv_disable(struct pbl_bt_adv *adv) {
  s_disabled_adv = adv;
}

// Payloads
////////////////////////////////////////////////////////////////

static struct {
  int count;
  uint8_t flags;
  uint16_t uuid16;
  uint8_t num_uuids16;
  bool uuids16_is_complete;
  char name[32];
  bool name_is_complete;
  bool tx_pwr_lvl_is_present;
  int8_t tx_pwr_lvl;
} s_adv;

static struct {
  int count;
  uint8_t mfg_data[32];
  uint8_t mfg_data_len;
} s_rsp;

static int s_set_fields_ret;
static int s_rsp_set_fields_ret;
static int s_set_data_count;
static int s_rsp_set_data_count;
static int s_set_data_ret;

int ble_gap_adv_set_fields(const struct ble_hs_adv_fields *fields) {
  s_adv.count++;
  s_adv.flags = fields->flags;
  s_adv.num_uuids16 = fields->num_uuids16;
  s_adv.uuid16 = fields->num_uuids16 > 0 ? fields->uuids16[0].value : 0;
  s_adv.uuids16_is_complete = fields->uuids16_is_complete;
  memset(s_adv.name, 0, sizeof(s_adv.name));
  if (fields->name_len > 0) {
    memcpy(s_adv.name, fields->name, fields->name_len);
  }
  s_adv.name_is_complete = fields->name_is_complete;
  s_adv.tx_pwr_lvl_is_present = fields->tx_pwr_lvl_is_present;
  s_adv.tx_pwr_lvl = fields->tx_pwr_lvl;
  return s_set_fields_ret;
}

int ble_gap_adv_rsp_set_fields(const struct ble_hs_adv_fields *fields) {
  s_rsp.count++;
  pbl_test_assert_le(fields->mfg_data_len, sizeof(s_rsp.mfg_data));
  s_rsp.mfg_data_len = fields->mfg_data_len;
  if (fields->mfg_data_len > 0) {
    memcpy(s_rsp.mfg_data, fields->mfg_data, fields->mfg_data_len);
  }
  return s_rsp_set_fields_ret;
}

int ble_gap_adv_set_data(const uint8_t *data, int data_len) {
  pbl_test_assert_eq(data_len, 0);
  s_set_data_count++;
  return s_set_data_ret;
}

int ble_gap_adv_rsp_set_data(const uint8_t *data, int data_len) {
  pbl_test_assert_eq(data_len, 0);
  s_rsp_set_data_count++;
  return 0;
}

int pbl_bt_gap_event_handler(struct ble_gap_event *event, void *arg) {
  return 0;
}

// Analytics timers
////////////////////////////////////////////////////////////////

static bool s_short_timer;
static bool s_long_timer;

void sys_pbl_analytics_timer_start(enum pbl_analytics_key key) {
  if (key == PBL_ANALYTICS_KEY(ble_adv_short_intvl_time_ms)) {
    s_short_timer = true;
  } else if (key == PBL_ANALYTICS_KEY(ble_adv_long_intvl_time_ms)) {
    s_long_timer = true;
  }
}

void sys_pbl_analytics_timer_stop(enum pbl_analytics_key key) {
  if (key == PBL_ANALYTICS_KEY(ble_adv_short_intvl_time_ms)) {
    s_short_timer = false;
  } else if (key == PBL_ANALYTICS_KEY(ble_adv_long_intvl_time_ms)) {
    s_long_timer = false;
  }
}

PBL_TEST_SETUP(bt_advertising) {
  s_config = nullptr;
  s_stop_count = 0;
  s_enabled_adv = nullptr;
  s_enabled_secs = 0;
  s_disabled_adv = nullptr;
  memset(&s_adv, 0, sizeof(s_adv));
  memset(&s_rsp, 0, sizeof(s_rsp));
  s_set_fields_ret = 0;
  s_rsp_set_fields_ret = 0;
  s_set_data_count = 0;
  s_rsp_set_data_count = 0;
  s_set_data_ret = 0;
  s_short_timer = false;
  s_long_timer = false;
  strcpy(s_device_name, "Pebble 1234");

  bt_advertising_init();
  pbl_test_assert(s_config != nullptr);
}

static struct pbl_bt_adv *prv_discovery(void) {
  return s_config->advs[0];
}

PBL_TEST(bt_advertising, init_starts_the_engine) {
  pbl_test_assert_eq(s_config->short_interval_ms, 20);
  pbl_test_assert_eq(s_config->long_interval_ms, 1022);
  pbl_test_assert_eq(s_config->churn_threshold, 3);
  pbl_test_assert_eq(s_config->churn_window_secs, 60);
  pbl_test_assert(s_config->gap_event == pbl_bt_gap_event_handler);
  pbl_test_assert(s_config->changed != nullptr);
#ifdef CONFIG_SERVICE_BLUETOOTH_ADV_RECONNECT
  // Discovery first, it takes precedence.
  pbl_test_assert_eq(s_config->num_advs, 2);
  pbl_test_assert(s_config->advs[1] != prv_discovery());
  pbl_test_assert_eq(s_config->advs[1]->resume_short_secs, 30);
#else
  pbl_test_assert_eq(s_config->num_advs, 1);
#endif
  // Discovery is left as it is when a connection ends.
  pbl_test_assert_eq(prv_discovery()->resume_short_secs, 0);
}

PBL_TEST(bt_advertising, deinit_stops_the_engine) {
  bt_advertising_deinit();
  pbl_test_assert_eq(s_stop_count, 1);
}

PBL_TEST(bt_advertising, discoverable) {
  bt_advertising_set_discoverable(true);
  pbl_test_assert_ptr_eq(s_enabled_adv, prv_discovery());
  // Time to install or open the phone app.
  pbl_test_assert_eq(s_enabled_secs, 5 * 60);

  bt_advertising_set_discoverable(false);
  pbl_test_assert_ptr_eq(s_disabled_adv, prv_discovery());
}

PBL_TEST(bt_advertising, reconnectable) {
  bt_advertising_set_reconnectable(true);
#ifdef CONFIG_SERVICE_BLUETOOTH_ADV_RECONNECT
  pbl_test_assert_ptr_eq(s_enabled_adv, s_config->advs[1]);
  pbl_test_assert_eq(s_enabled_secs, 30);
#else
  pbl_test_assert(s_enabled_adv == nullptr);
#endif

  bt_advertising_set_reconnectable(false);
#ifdef CONFIG_SERVICE_BLUETOOTH_ADV_RECONNECT
  pbl_test_assert_ptr_eq(s_disabled_adv, s_config->advs[1]);
#else
  pbl_test_assert(s_disabled_adv == nullptr);
#endif
}

PBL_TEST(bt_advertising, discovery_payload) {
  pbl_test_assert_eq(prv_discovery()->set_data(), 0);

  pbl_test_assert_eq(s_adv.count, 1);
#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
  // Phones that pair also connect over Classic.
  pbl_test_assert_eq(s_adv.flags, BLE_HS_ADV_F_DISC_GEN);
#else
  pbl_test_assert_eq(s_adv.flags, BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
#endif
  pbl_test_assert_eq(s_adv.num_uuids16, 1);
  pbl_test_assert_eq(s_adv.uuid16, PBL_BT_PPS_UUID_16BIT);
  pbl_test_assert(s_adv.uuids16_is_complete);
  pbl_test_assert_str_eq(s_adv.name, "Pebble 1234");
  pbl_test_assert(s_adv.name_is_complete);
  pbl_test_assert(s_adv.tx_pwr_lvl_is_present);
  pbl_test_assert_eq(s_adv.tx_pwr_lvl, BLE_HS_ADV_TX_PWR_LVL_AUTO);

  // The scan response tells the watch apart.
  static const uint8_t expected[] = {
    0xea,
    0x0e, // Vendor
    0x00, // Payload type
    'Q',
    '1',
    '2',
    '3',
    '4',
    '5',
    '6',
    '7',
    '8',
    '9',
    'A',
    'B',
    0x42,                  // Hardware platform
    WATCH_INFO_COLOR_PINK, //
    9,
    8,
    7,    // Firmware version
    0x00, // Not the recovery firmware
  };
  pbl_test_assert_eq(s_rsp.count, 1);
  pbl_test_assert_eq(s_rsp.mfg_data_len, sizeof(expected));
  pbl_test_assert_mem_eq(s_rsp.mfg_data, expected, sizeof(expected));
}

PBL_TEST(bt_advertising, longest_name_fits_whole) {
  strcpy(s_device_name, "Pebble Time Round 2");
  pbl_test_assert_eq(strlen(s_device_name), PBL_BT_DEVICE_NAME_BUFFER_SIZE - 1);

  pbl_test_assert_eq(prv_discovery()->set_data(), 0);
  pbl_test_assert_str_eq(s_adv.name, "Pebble Time Round 2");
  pbl_test_assert(s_adv.name_is_complete);
}

PBL_TEST(bt_advertising, unterminated_name) {
  memset(s_device_name, 'x', sizeof(s_device_name));

  pbl_test_assert_eq(prv_discovery()->set_data(), 0);
  pbl_test_assert_eq(strlen(s_adv.name), PBL_BT_DEVICE_NAME_BUFFER_SIZE - 1);
}

PBL_TEST(bt_advertising, discovery_payload_errors) {
  s_set_fields_ret = BLE_HS_EMSGSIZE;
  pbl_test_assert_eq(prv_discovery()->set_data(), BLE_HS_EMSGSIZE);
  // No scan response for a payload that failed.
  pbl_test_assert_eq(s_rsp.count, 0);

  s_set_fields_ret = 0;
  s_rsp_set_fields_ret = BLE_HS_EBUSY;
  pbl_test_assert_eq(prv_discovery()->set_data(), BLE_HS_EBUSY);
}

#ifdef CONFIG_SERVICE_BLUETOOTH_ADV_RECONNECT
PBL_TEST(bt_advertising, reconnect_payload_is_empty) {
  struct pbl_bt_adv *reconnect = s_config->advs[1];

  pbl_test_assert_eq(reconnect->set_data(), 0);
  pbl_test_assert_eq(s_set_data_count, 1);
  pbl_test_assert_eq(s_rsp_set_data_count, 1);
  pbl_test_assert_eq(s_adv.count, 0);

  s_set_data_ret = BLE_HS_EBUSY;
  pbl_test_assert_eq(reconnect->set_data(), BLE_HS_EBUSY);
  pbl_test_assert_eq(s_rsp_set_data_count, 1);
}
#endif

PBL_TEST(bt_advertising, interval_timers) {
  s_config->changed(prv_discovery(), true);
  pbl_test_assert(s_short_timer);
  pbl_test_assert(!s_long_timer);

  s_config->changed(prv_discovery(), false);
  pbl_test_assert(!s_short_timer);
  pbl_test_assert(s_long_timer);

  // Nothing on air.
  s_config->changed(nullptr, false);
  pbl_test_assert(!s_short_timer);
  pbl_test_assert(!s_long_timer);
}
