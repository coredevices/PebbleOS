/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/net/wifi.h>
#include <pbl/util/size.h>

#include <pbl_test.h>

#define CAPA_PRIVACY 0x0010U

// An RSN element with CCMP and the authentication suites given
#define RSN(akm...)                                                                           \
  48U, 14U + sizeof((uint8_t[]){akm}), 1U, 0U, 0x00U, 0x0fU, 0xacU, 4U, 1U, 0U, 0x00U, 0x0fU, \
      0xacU, 4U, sizeof((uint8_t[]){akm}) / 4U, 0U, akm

#define AKM(n) 0x00U, 0x0fU, 0xacU, (n)

static int s_update_ret;
static int s_num_updates;
static uint8_t s_mgmt[64];
static size_t s_mgmt_len;
static int s_auth_status;
static int s_num_auth_required;
static int s_num_mgmt;
static struct pbl_wifi_connect_result s_result;
static int8_t s_threshold;
static uint8_t s_hysteresis;
static int s_num_signal;
static bool s_signal_low;
static int8_t s_signal_dbm;

static int prv_start(const struct pbl_wifi *wifi) {
  return 0;
}

static int prv_stop(const struct pbl_wifi *wifi) {
  return 0;
}

static int prv_set_addr(const struct pbl_wifi *wifi, const uint8_t *addr) {
  return 0;
}

static int prv_update_channels(const struct pbl_wifi *wifi) {
  s_num_updates++;
  return s_update_ret;
}

static int prv_send_mgmt(const struct pbl_wifi *wifi, const uint8_t *frame, size_t len) {
  memcpy(s_mgmt, frame, len);
  s_mgmt_len = len;
  return 0;
}

static int prv_auth_done(const struct pbl_wifi *wifi, uint16_t status) {
  s_auth_status = status;
  return 0;
}

static int prv_set_signal_threshold(const struct pbl_wifi *wifi, int8_t dbm,
                                    uint8_t hysteresis_db) {
  s_threshold = dbm;
  s_hysteresis = hysteresis_db;
  return 0;
}

static const struct pbl_wifi_ops s_ops = {
  .start = prv_start,
  .stop = prv_stop,
  .set_addr = prv_set_addr,
  .update_channels = prv_update_channels,
  .send_mgmt = prv_send_mgmt,
  .auth_done = prv_auth_done,
  .set_signal_threshold = prv_set_signal_threshold,
};

static const struct pbl_wifi_ops s_basic_ops = {
  .start = prv_start,
  .stop = prv_stop,
};

PBL_WIFI_STATE_DEFINE(s_wifi);
static const struct pbl_wifi s_wifi = PBL_WIFI_INIT(s_wifi, "wifi", nullptr, &s_ops);

PBL_WIFI_STATE_DEFINE(s_basic);
static const struct pbl_wifi s_basic = PBL_WIFI_INIT(s_basic, "basic", nullptr, &s_basic_ops);

static void prv_auth_required(const struct pbl_wifi *wifi, const uint8_t bssid[PBL_WIFI_ADDR_LEN],
                              void *arg) {
  s_num_auth_required++;
}

static void prv_mgmt(const struct pbl_wifi *wifi, const uint8_t *frame, size_t len, void *arg) {
  s_num_mgmt++;
}

static void prv_connected(const struct pbl_wifi *wifi, const struct pbl_wifi_connect_result *result,
                          void *arg) {
  s_result = *result;
}

static void prv_signal(const struct pbl_wifi *wifi, bool low, int8_t rssi_dbm, void *arg) {
  s_num_signal++;
  s_signal_low = low;
  s_signal_dbm = rssi_dbm;
}

static const struct pbl_wifi_callbacks s_callbacks = {
  .signal = prv_signal,
  .auth_required = prv_auth_required,
  .mgmt = prv_mgmt,
  .connected = prv_connected,
};

static enum pbl_wifi_security prv_security(const uint8_t *ies, size_t len, uint16_t capability) {
  const struct pbl_wifi_bss bss = {
    .capability = capability,
    .ies = ies,
    .ies_len = len,
  };

  return pbl_wifi_get_security(&bss);
}

static const struct pbl_wifi_chan *prv_find_chan(const struct pbl_wifi_chan *chans, size_t num,
                                                 uint16_t freq) {
  for (size_t i = 0U; i < num; i++) {
    if (chans[i].freq_mhz == freq) {
      return &chans[i];
    }
  }

  return nullptr;
}

PBL_TEST_SETUP(net_wifi) {
  if (!pbl_device_is_ready(&s_wifi.dev)) {
    pbl_test_assert_eq(pbl_device_init(&s_wifi.dev), 0);
    pbl_test_assert_eq(pbl_device_init(&s_basic.dev), 0);
  }

  pbl_test_assert_eq(pbl_wifi_set_callbacks(&s_wifi, &s_callbacks, nullptr), 0);
  pbl_test_assert_eq(pbl_wifi_set_country(&s_wifi, "00"), 0);

  s_update_ret = 0;
  s_num_updates = 0;
  s_mgmt_len = 0U;
  s_auth_status = -1;
  s_num_auth_required = 0;
  s_num_mgmt = 0;
  s_result = (struct pbl_wifi_connect_result){0};
  s_threshold = 0;
  s_hysteresis = 0U;
  s_num_signal = 0;
  s_signal_low = false;
  s_signal_dbm = 0;
}

PBL_TEST_TEARDOWN(net_wifi) {
  (void)pbl_wifi_stop(&s_wifi);
  (void)pbl_wifi_stop(&s_basic);
}

PBL_TEST(net_wifi, security_open_and_wep) {
  pbl_test_assert_eq(prv_security(nullptr, 0U, 0U), PBL_WIFI_SECURITY_OPEN);
  pbl_test_assert_eq(prv_security(nullptr, 0U, CAPA_PRIVACY), PBL_WIFI_SECURITY_WEP);
}

PBL_TEST(net_wifi, security_rsn) {
  static const uint8_t s_wpa2[] = {RSN(AKM(2))};
  static const uint8_t s_wpa2_sha256[] = {RSN(AKM(6))};
  static const uint8_t s_wpa3[] = {RSN(AKM(8))};
  static const uint8_t s_mixed[] = {RSN(AKM(2), AKM(8))};
  static const uint8_t s_owe[] = {RSN(AKM(18))};
  static const uint8_t s_eap[] = {RSN(AKM(1))};
  static const uint8_t s_other[] = {RSN(AKM(200))};

  pbl_test_assert_eq(prv_security(s_wpa2, sizeof(s_wpa2), CAPA_PRIVACY),
                     PBL_WIFI_SECURITY_WPA2_PSK);
  pbl_test_assert_eq(prv_security(s_wpa2_sha256, sizeof(s_wpa2_sha256), CAPA_PRIVACY),
                     PBL_WIFI_SECURITY_WPA2_PSK);
  pbl_test_assert_eq(prv_security(s_wpa3, sizeof(s_wpa3), CAPA_PRIVACY),
                     PBL_WIFI_SECURITY_WPA3_SAE);
  pbl_test_assert_eq(prv_security(s_mixed, sizeof(s_mixed), CAPA_PRIVACY),
                     PBL_WIFI_SECURITY_WPA2_WPA3);
  pbl_test_assert_eq(prv_security(s_owe, sizeof(s_owe), CAPA_PRIVACY), PBL_WIFI_SECURITY_OWE);
  pbl_test_assert_eq(prv_security(s_eap, sizeof(s_eap), CAPA_PRIVACY),
                     PBL_WIFI_SECURITY_ENTERPRISE);
  pbl_test_assert_eq(prv_security(s_other, sizeof(s_other), CAPA_PRIVACY),
                     PBL_WIFI_SECURITY_UNKNOWN);
}

PBL_TEST(net_wifi, security_rsn_defaults_and_errors) {
  // Without its suite lists, an RSN element stands for the authentication server
  static const uint8_t s_short[] = {48U, 2U, 1U, 0U};
  static const uint8_t s_version[] = {48U, 2U, 2U, 0U};
  // Two suites announced, one there
  static const uint8_t s_truncated[] = {
    48U, 18U, 1U, 0U, 0x00U, 0x0fU, 0xacU, 4U, 1U, 0U, 0x00U, 0x0fU, 0xacU, 4U, 2U, 0U, AKM(8),
  };
  // The pairwise list runs past the element
  static const uint8_t s_bad_list[] = {48U, 8U, 1U, 0U, 0x00U, 0x0fU, 0xacU, 4U, 9U, 0U};

  pbl_test_assert_eq(prv_security(s_short, sizeof(s_short), CAPA_PRIVACY),
                     PBL_WIFI_SECURITY_ENTERPRISE);
  pbl_test_assert_eq(prv_security(s_version, sizeof(s_version), CAPA_PRIVACY),
                     PBL_WIFI_SECURITY_UNKNOWN);
  pbl_test_assert_eq(prv_security(s_truncated, sizeof(s_truncated), CAPA_PRIVACY),
                     PBL_WIFI_SECURITY_WPA3_SAE);
  pbl_test_assert_eq(prv_security(s_bad_list, sizeof(s_bad_list), CAPA_PRIVACY),
                     PBL_WIFI_SECURITY_UNKNOWN);
}

PBL_TEST(net_wifi, security_wpa) {
  static const uint8_t s_wpa[] = {
    0U,    3U,    'n', 'e',   't',   221U,  22U,   0x00U, 0x50U, 0xf2U,
    1U,    1U,    0U,  0x00U, 0x50U, 0xf2U, 2U,    1U,    0U,    0x00U,
    0x50U, 0xf2U, 2U,  1U,    0U,    0x00U, 0x50U, 0xf2U, 2U,
  };
  // Another vendor's element first
  static const uint8_t s_vendor[] = {221U,  4U,    0x00U, 0x10U, 0x18U, 2U,    221U,  22U,
                                     0x00U, 0x50U, 0xf2U, 1U,    1U,    0U,    0x00U, 0x50U,
                                     0xf2U, 2U,    1U,    0U,    0x00U, 0x50U, 0xf2U, 2U,
                                     1U,    0U,    0x00U, 0x50U, 0xf2U, 1U};

  pbl_test_assert_eq(prv_security(s_wpa, sizeof(s_wpa), CAPA_PRIVACY), PBL_WIFI_SECURITY_WPA_PSK);
  pbl_test_assert_eq(prv_security(s_vendor, sizeof(s_vendor), CAPA_PRIVACY),
                     PBL_WIFI_SECURITY_ENTERPRISE);
}

PBL_TEST(net_wifi, find_ie) {
  static const uint8_t s_ies[] = {0U, 3U, 'n', 'e', 't', 1U, 1U, 0x82U, 3U, 5U};
  size_t len;
  const uint8_t *ie;

  ie = pbl_wifi_find_ie(s_ies, sizeof(s_ies), 1U, &len);
  pbl_test_assert(ie == &s_ies[7]);
  pbl_test_assert_eq(len, 1);

  // An element past the end is not found
  pbl_test_assert(pbl_wifi_find_ie(s_ies, sizeof(s_ies), 3U, &len) == nullptr);
  pbl_test_assert(pbl_wifi_find_ie(s_ies, 1U, 0U, &len) == nullptr);
}

PBL_TEST(net_wifi, country_default) {
  struct pbl_wifi_chan chans[PBL_WIFI_CHANS_MAX];
  const struct pbl_wifi_chan *c;
  char country[3];
  size_t num;

  pbl_wifi_get_country(&s_basic, country);
  pbl_test_assert_str_eq(country, "00");

  // Anywhere: channels 12 and 13 and the 5 GHz ones only listen
  num = pbl_wifi_get_channels(&s_basic, chans);
  pbl_test_assert_eq(num, 38);
  c = prv_find_chan(chans, num, 2412U);
  pbl_test_assert(c != nullptr && !c->passive && c->power_dbm == 20U);
  c = prv_find_chan(chans, num, 2467U);
  pbl_test_assert(c != nullptr && c->passive);
  c = prv_find_chan(chans, num, 5180U);
  pbl_test_assert(c != nullptr && c->passive);
  c = prv_find_chan(chans, num, 5825U);
  pbl_test_assert(c != nullptr && c->passive);

  for (size_t i = 1U; i < num; i++) {
    pbl_test_assert(chans[i - 1U].freq_mhz < chans[i].freq_mhz);
  }
}

PBL_TEST(net_wifi, country_rules) {
  struct pbl_wifi_chan chans[PBL_WIFI_CHANS_MAX];
  const struct pbl_wifi_chan *c;
  size_t num;

  pbl_test_assert_eq(pbl_wifi_set_country(&s_wifi, "US"), 0);
  num = pbl_wifi_get_channels(&s_wifi, chans);
  pbl_test_assert_eq(num, 36);
  pbl_test_assert(prv_find_chan(chans, num, 2467U) == nullptr);
  c = prv_find_chan(chans, num, 5180U);
  pbl_test_assert(c != nullptr && !c->passive && c->power_dbm == 23U);
  c = prv_find_chan(chans, num, 5260U);
  pbl_test_assert(c != nullptr && c->passive);

  pbl_test_assert_eq(pbl_wifi_set_country(&s_wifi, "DE"), 0);
  num = pbl_wifi_get_channels(&s_wifi, chans);
  pbl_test_assert_eq(num, 37);
  c = prv_find_chan(chans, num, 2472U);
  pbl_test_assert(c != nullptr && !c->passive);
  c = prv_find_chan(chans, num, 5745U);
  pbl_test_assert(c != nullptr && c->power_dbm == 13U);
}

PBL_TEST(net_wifi, country_invalid) {
  char country[3];

  pbl_test_assert_eq(pbl_wifi_set_country(&s_wifi, "XX"), -EINVAL);
  pbl_test_assert_eq(pbl_wifi_set_country(&s_wifi, "us"), -EINVAL);
  pbl_test_assert_eq(pbl_wifi_set_country(&s_wifi, "USA"), -EINVAL);
  pbl_test_assert_eq(pbl_wifi_set_country(&s_wifi, "U"), -EINVAL);

  pbl_wifi_get_country(&s_wifi, country);
  pbl_test_assert_str_eq(country, "00");
}

PBL_TEST(net_wifi, country_while_started) {
  char country[3];

  pbl_test_assert_eq(pbl_wifi_start(&s_wifi), 0);
  pbl_test_assert_eq(pbl_wifi_set_country(&s_wifi, "JP"), 0);
  pbl_test_assert_eq(s_num_updates, 1);

  // A controller that cannot take the channels keeps the country it had
  s_update_ret = -EIO;
  pbl_test_assert_eq(pbl_wifi_set_country(&s_wifi, "US"), -EIO);
  pbl_wifi_get_country(&s_wifi, country);
  pbl_test_assert_str_eq(country, "JP");

  pbl_test_assert_eq(pbl_wifi_start(&s_basic), 0);
  pbl_test_assert_eq(pbl_wifi_set_country(&s_basic, "US"), -EBUSY);
  pbl_test_assert_eq(pbl_wifi_stop(&s_basic), 0);
  pbl_test_assert_eq(pbl_wifi_set_country(&s_basic, "US"), 0);
  pbl_test_assert_eq(pbl_wifi_set_country(&s_basic, "00"), 0);
}

PBL_TEST(net_wifi, set_addr) {
  static const uint8_t s_addr[PBL_WIFI_ADDR_LEN] = {0x02U, 1U, 2U, 3U, 4U, 5U};
  static const uint8_t s_group[PBL_WIFI_ADDR_LEN] = {0x03U, 1U, 2U, 3U, 4U, 5U};
  static const uint8_t s_zero[PBL_WIFI_ADDR_LEN];

  pbl_test_assert_eq(pbl_wifi_set_addr(&s_wifi, s_addr), 0);
  pbl_test_assert_eq(pbl_wifi_set_addr(&s_wifi, nullptr), 0);
  pbl_test_assert_eq(pbl_wifi_set_addr(&s_wifi, s_group), -EINVAL);
  pbl_test_assert_eq(pbl_wifi_set_addr(&s_wifi, s_zero), -EINVAL);
  pbl_test_assert_eq(pbl_wifi_set_addr(&s_basic, s_addr), -ENOSYS);

  pbl_test_assert_eq(pbl_wifi_start(&s_wifi), 0);
  pbl_test_assert_eq(pbl_wifi_set_addr(&s_wifi, s_addr), -EBUSY);
}

PBL_TEST(net_wifi, external_auth) {
  static const uint8_t s_frame[30] = {0xb0U};
  struct pbl_wifi_link link;

  pbl_test_assert_eq(pbl_wifi_send_mgmt(&s_wifi, s_frame, sizeof(s_frame)), -ENETDOWN);
  pbl_test_assert_eq(pbl_wifi_auth_done(&s_wifi, 0U), -ENETDOWN);
  pbl_test_assert_eq(pbl_wifi_send_mgmt(&s_basic, s_frame, sizeof(s_frame)), -ENOSYS);
  pbl_test_assert_eq(pbl_wifi_auth_done(&s_basic, 0U), -ENOSYS);
  pbl_test_assert_eq(pbl_wifi_get_link(&s_basic, &link), -ENOSYS);

  pbl_test_assert_eq(pbl_wifi_start(&s_wifi), 0);
  pbl_test_assert_eq(pbl_wifi_send_mgmt(&s_wifi, s_frame, sizeof(s_frame)), 0);
  pbl_test_assert_eq(s_mgmt_len, sizeof(s_frame));
  pbl_test_assert_eq(s_mgmt[0], 0xb0);
  pbl_test_assert_eq(pbl_wifi_auth_done(&s_wifi, 15U), 0);
  pbl_test_assert_eq(s_auth_status, 15);
}

PBL_TEST(net_wifi, reports) {
  static const uint8_t s_bssid[PBL_WIFI_ADDR_LEN] = {0x02U, 9U, 8U, 7U, 6U, 5U};
  static const uint8_t s_ies[] = {48U, 2U, 1U, 0U};
  const struct pbl_wifi_connect_result result = {
    .bssid = {0x02U, 9U, 8U, 7U, 6U, 5U},
    .freq_mhz = 5180U,
    .resp_ies = s_ies,
    .resp_ies_len = sizeof(s_ies),
  };

  pbl_wifi_report_auth_required(&s_wifi, s_bssid);
  pbl_test_assert_eq(s_num_auth_required, 1);

  pbl_wifi_report_mgmt(&s_wifi, s_ies, sizeof(s_ies));
  pbl_test_assert_eq(s_num_mgmt, 1);

  pbl_wifi_report_connected(&s_wifi, &result);
  pbl_test_assert_eq(s_result.status, 0);
  pbl_test_assert_eq(s_result.freq_mhz, 5180);
  pbl_test_assert(s_result.resp_ies == s_ies);
  pbl_test_assert_eq(memcmp(s_result.bssid, s_bssid, sizeof(s_bssid)), 0);

  // Without callbacks, nothing is called
  pbl_test_assert_eq(pbl_wifi_set_callbacks(&s_basic, nullptr, nullptr), 0);
  pbl_wifi_report_mgmt(&s_basic, s_ies, sizeof(s_ies));
  pbl_test_assert_eq(s_num_mgmt, 1);
}

PBL_TEST(net_wifi, signal_threshold) {
  pbl_test_assert_eq(pbl_wifi_set_signal_threshold(&s_wifi, -70, 4U), -ENETDOWN);
  pbl_test_assert_eq(pbl_wifi_set_signal_threshold(&s_basic, -70, 4U), -ENOSYS);

  pbl_test_assert_eq(pbl_wifi_start(&s_wifi), 0);
  pbl_test_assert_eq(pbl_wifi_set_signal_threshold(&s_wifi, -70, 4U), 0);
  pbl_test_assert_eq(s_threshold, -70);
  pbl_test_assert_eq(s_hysteresis, 4);

  pbl_wifi_report_signal(&s_wifi, true, -75);
  pbl_test_assert_eq(s_num_signal, 1);
  pbl_test_assert(s_signal_low);
  pbl_test_assert_eq(s_signal_dbm, -75);

  pbl_wifi_report_signal(&s_wifi, false, -60);
  pbl_test_assert_eq(s_num_signal, 2);
  pbl_test_assert(!s_signal_low);
}
