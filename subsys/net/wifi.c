/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/drivers/net/wifi.h>
#include <pbl/kernel/mutex.h>
#include <pbl/logging/logging.h>
#include <pbl/net/wifi.h>
#include <pbl/util/byteorder.h>

#include <pbl_wpa.h>

PBL_LOG_MODULE_DECLARE(net, CONFIG_NET_LOG_LEVEL);

static_assert(PBL_WIFI_MTU == PBL_NET__MTU);
static_assert(PBL_WIFI_SSID_MAX == PBL_NET_WIFI_SSID_MAX);
static_assert((int)PBL_WIFI_SECURITY_UNKNOWN == (int)PBL_NET_WIFI_SECURITY_UNKNOWN);
static_assert((int)PBL_WIFI_SECURITY_WPA3_SAE == (int)PBL_NET_WIFI_SECURITY_WPA3_SAE);
static_assert((int)PBL_WPA_AUTH_OWE == (int)PBL_NET_WIFI_AUTH_OWE);
static_assert((int)PBL_WPA_FAILURE_LOST + 1 == (int)PBL_NET_WIFI_FAILURE_LOST);

// Frames taken per run, so timers and callers get the lock in between
#define RX_BUDGET 16U

#define IE_SSID      0U
#define ETHERTYPE_AT 12U
#define BASE_5G_MHZ  5000U

static struct pbl_net__if *s_nif;
static PBL_MUTEX_DEFINE(s_lock);
static bool s_started;
static bool s_power_save;
static uint16_t s_listen_interval;
// Held while a network is given to the callback, so that none follows the end of the scan
static PBL_MUTEX_DEFINE(s_scan_lock);
static pbl_net_wifi_scan_cb s_scan_cb;
static void *s_scan_arg;
// What the supplicant told, which it tells on its own thread
static PBL_MUTEX_DEFINE(s_status_lock);
static struct pbl_net_wifi_status s_status;
// Unless a country was set, that of the access point holds until its network is given up on or no
// longer found, so that the station can move within it, then the one before
static PBL_MUTEX_DEFINE(s_country_lock);
static bool s_country_set;
static bool s_country_adopted;
static char s_country_prev[3];
// Frames that find no free buffer are read here and dropped, so the controller keeps receiving
static uint8_t s_drain[PBL_WIFI_FRAME_MAX];

static int prv_send(struct pbl_net__if *nif, struct pbl_net__buf *b) {
  const struct pbl_wifi_buf frame = {pbl_net__buf_data(b), b->len};
  int ret;

  ret = pbl_wifi_send(WIFI, &frame, 1U);
  if (ret != 0) {
    nif->stats.tx_dropped++;
  }

  pbl_net__buf_free(b);

  return ret;
}

// The controller takes every group frame of the network
static void prv_set_filter(struct pbl_net__if *nif, const uint8_t (*mcast)[PBL_NET__MAC_LEN],
                           size_t num_mcast) {
}

static const struct pbl_net__if_ops s_ops = {
  .send = prv_send,
  .set_filter = prv_set_filter,
};

struct pbl_net__if *pbl_net__wifi_add(void) {
  static const uint8_t mac[PBL_NET__MAC_LEN];

  s_started = false;
  s_scan_cb = nullptr;
  s_nif = (WIFI != nullptr) ? pbl_net__if_add(&s_ops, nullptr, mac, PBL_NET__MTU) : nullptr;
  if (s_nif != nullptr) {
    (void)snprintf(s_nif->name, sizeof(s_nif->name), "wlan0");
  }

  return s_nif;
}

bool pbl_net__wifi_poll(void) {
  uint32_t n;

  if (!s_started) {
    return false;
  }

  for (n = 0U; n < RX_BUDGET; n++) {
    struct pbl_net__buf *b = pbl_net__buf_alloc(PBL_NET__BUF_RX, 0U);
    int ret;

    if (b == nullptr) {
      ret = pbl_wifi_recv(WIFI, s_drain, sizeof(s_drain));
      if (ret < 0) {
        break;
      }
      s_nif->stats.rx_dropped++;
      continue;
    }

    ret = pbl_wifi_recv(WIFI, b->data, sizeof(b->data));
    if (ret < 0) {
      pbl_net__buf_free(b);
      if (ret == -EMSGSIZE) {
        continue;
      }
      break;
    }

    if ((size_t)ret >= PBL_NET__ETH_HDR_LEN &&
        pbl_get_be16(&b->data[ETHERTYPE_AT]) == PBL_WPA_ETHERTYPE) {
      pbl_wpa_input(&b->data[PBL_NET__MAC_LEN], &b->data[PBL_NET__ETH_HDR_LEN],
                    (size_t)ret - PBL_NET__ETH_HDR_LEN);
      pbl_net__buf_free(b);
      continue;
    }

    b->len = (uint16_t)ret;
    pbl_net__eth_input(s_nif, b);
  }

  return n == RX_BUDGET;
}

static void prv_rx_ready(const struct pbl_wifi *wifi, void *arg) {
  pbl_net__wifi_kick();
}

static void prv_scan_end(void) {
  pbl_net_wifi_scan_cb cb;
  void *arg;

  pbl_mutex_lock(&s_scan_lock, PBL_FOREVER);
  cb = s_scan_cb;
  arg = s_scan_arg;
  s_scan_cb = nullptr;
  pbl_mutex_unlock(&s_scan_lock);

  if (cb != nullptr) {
    cb(nullptr, arg);
  }
}

static void prv_scan_result(const struct pbl_wifi *wifi, const struct pbl_wifi_bss *bss,
                            void *arg) {
  pbl_wpa_report_scan_result(bss);

  pbl_mutex_lock(&s_scan_lock, PBL_FOREVER);

  if (s_scan_cb != nullptr) {
    struct pbl_net_wifi_scan_result result = {
      .freq_mhz = bss->freq_mhz,
      .rssi_dbm = bss->rssi_dbm,
      .security = (enum pbl_net_wifi_security)pbl_wifi_get_security(bss),
    };
    size_t len;
    const uint8_t *ssid = pbl_wifi_find_ie(bss->ies, bss->ies_len, IE_SSID, &len);

    memcpy(result.bssid, bss->bssid, sizeof(result.bssid));
    if (ssid != nullptr && len <= sizeof(result.ssid)) {
      memcpy(result.ssid, ssid, len);
      result.ssid_len = len;
    }

    s_scan_cb(&result, s_scan_arg);
  }

  pbl_mutex_unlock(&s_scan_lock);
}

static void prv_scan_done(const struct pbl_wifi *wifi, int status, void *arg) {
  pbl_wpa_report_scan_done(status);
}

static void prv_auth_required(const struct pbl_wifi *wifi, const uint8_t bssid[PBL_WIFI_ADDR_LEN],
                              void *arg) {
  pbl_wpa_report_auth_required(bssid);
}

static void prv_mgmt(const struct pbl_wifi *wifi, const uint8_t *frame, size_t len, void *arg) {
  pbl_wpa_report_mgmt(frame, len);
}

static void prv_connected(const struct pbl_wifi *wifi, const struct pbl_wifi_connect_result *result,
                          void *arg) {
  pbl_wpa_report_connected(result);
}

static void prv_disconnected(const struct pbl_wifi *wifi, uint16_t reason, void *arg) {
  pbl_wpa_report_disconnected(reason);
}

static const struct pbl_wifi_callbacks s_wifi_callbacks = {
  .rx_ready = prv_rx_ready,
  .scan_result = prv_scan_result,
  .scan_done = prv_scan_done,
  .auth_required = prv_auth_required,
  .mgmt = prv_mgmt,
  .connected = prv_connected,
  .disconnected = prv_disconnected,
};

static void prv_link(bool up, uint32_t events) {
  if (!pbl_net__lock()) {
    return;
  }

  pbl_net__link_changed(s_nif, up);
  pbl_net__event(s_nif, events);
  pbl_net__unlock();
}

static void prv_event(void) {
  if (!pbl_net__lock()) {
    return;
  }

  pbl_net__event(s_nif, PBL_NET_EVENT_WIFI);
  pbl_net__unlock();
}

static void prv_set_state(enum pbl_net_wifi_state state) {
  pbl_mutex_lock(&s_status_lock, PBL_FOREVER);
  s_status.state = state;
  pbl_mutex_unlock(&s_status_lock);
}

static void prv_restore_country(void) {
  pbl_mutex_lock(&s_country_lock, PBL_FOREVER);

  if (s_country_adopted) {
    (void)pbl_wifi_set_country(WIFI, s_country_prev);
    s_country_adopted = false;
  }

  pbl_mutex_unlock(&s_country_lock);
}

static void prv_adopt_country(const char country[2]) {
  const char code[3] = {country[0], country[1], '\0'};
  char now[3];

  if (code[0] == '\0') {
    prv_restore_country();
    return;
  }

  pbl_mutex_lock(&s_country_lock, PBL_FOREVER);

  if (!s_country_set) {
    pbl_wifi_get_country(WIFI, now);
    if (strcmp(code, now) != 0 && pbl_wifi_set_country(WIFI, code) == 0) {
      if (!s_country_adopted) {
        memcpy(s_country_prev, now, sizeof(s_country_prev));
        s_country_adopted = true;
      }
      PBL_LOG_DBG("country %s of the access point", code);
    }
  }

  pbl_mutex_unlock(&s_country_lock);
}

static void prv_wpa_joined(const struct pbl_wpa_link *link, void *arg) {
  prv_adopt_country(link->country);

  pbl_mutex_lock(&s_status_lock, PBL_FOREVER);
  s_status.state = PBL_NET_WIFI_STATE_CONNECTED;
  s_status.failure = PBL_NET_WIFI_FAILURE_NONE;
  s_status.failure_code = 0U;
  memcpy(s_status.bssid, link->bssid, sizeof(s_status.bssid));
  s_status.freq_mhz = link->freq_mhz;
  s_status.security = (enum pbl_net_wifi_security)link->security;
  s_status.mfp = link->mfp;
  pbl_mutex_unlock(&s_status_lock);

  PBL_LOG_DBG("joined, %u MHz", link->freq_mhz);
  prv_link(true, PBL_NET_EVENT_WIFI);
}

static void prv_wpa_left(void *arg) {
  pbl_mutex_lock(&s_status_lock, PBL_FOREVER);
  if (s_status.state == PBL_NET_WIFI_STATE_CONNECTED) {
    s_status.state = PBL_NET_WIFI_STATE_CONNECTING;
  }
  pbl_mutex_unlock(&s_status_lock);

  prv_link(false, PBL_NET_EVENT_WIFI);
}

static void prv_wpa_failed(enum pbl_wpa_failure failure, uint16_t code, void *arg) {
  if (failure == PBL_WPA_FAILURE_NOT_FOUND) {
    prv_restore_country();
  }

  pbl_mutex_lock(&s_status_lock, PBL_FOREVER);
  s_status.failure = (enum pbl_net_wifi_failure)(failure + 1);
  s_status.failure_code = code;
  pbl_mutex_unlock(&s_status_lock);

  PBL_LOG_DBG("not joined: failure %d, code %u", (int)failure, code);
  prv_event();
}

static void prv_wpa_scan_done(void *arg) {
  prv_scan_end();
}

static const struct pbl_wpa_callbacks s_wpa_callbacks = {
  .joined = prv_wpa_joined,
  .left = prv_wpa_left,
  .failed = prv_wpa_failed,
  .scan_done = prv_wpa_scan_done,
};

int pbl_net_wifi_start(void) {
  uint8_t mac[PBL_NET__MAC_LEN];
  int ret;

  if (!pbl_net__lock()) {
    return -ENETDOWN;
  }
  pbl_net__unlock();

  if (s_nif == nullptr) {
    return -ENODEV;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (s_started) {
    ret = -EALREADY;
    goto out;
  }

  ret = pbl_wifi_set_callbacks(WIFI, &s_wifi_callbacks, nullptr);
  if (ret != 0) {
    goto out;
  }

  ret = pbl_wifi_start(WIFI);
  if (ret != 0) {
    goto out;
  }

  ret = pbl_wifi_get_addr(WIFI, mac);
  if (ret != 0) {
    (void)pbl_wifi_stop(WIFI);
    goto out;
  }

  if (s_power_save) {
    (void)pbl_wifi_set_power_save(WIFI, true);
  }
  if (s_listen_interval != 0U) {
    (void)pbl_wifi_set_listen_interval(WIFI, s_listen_interval);
  }

  (void)pbl_net__lock();
  memcpy(s_nif->mac, mac, sizeof(s_nif->mac));
  pbl_net__ipv4ll_start(s_nif);
  s_started = true;
  pbl_net__unlock();

  ret = pbl_wpa_start(WIFI, &s_wpa_callbacks, nullptr);
  if (ret != 0) {
    (void)pbl_net__lock();
    s_started = false;
    pbl_net__unlock();
    (void)pbl_wifi_stop(WIFI);
    goto out;
  }

  pbl_mutex_lock(&s_status_lock, PBL_FOREVER);
  s_status = (struct pbl_net_wifi_status){.state = PBL_NET_WIFI_STATE_IDLE};
  pbl_mutex_unlock(&s_status_lock);
  prv_event();

out:
  pbl_mutex_unlock(&s_lock);

  return ret;
}

int pbl_net_wifi_stop(void) {
  int ret = -EALREADY;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (s_started) {
    (void)pbl_wpa_stop();

    (void)pbl_net__lock();
    s_started = false;
    pbl_net__link_changed(s_nif, false);
    pbl_net__unlock();

    ret = pbl_wifi_stop(WIFI);
    prv_restore_country();
    prv_scan_end();
    prv_set_state(PBL_NET_WIFI_STATE_STOPPED);
    prv_event();
  }

  pbl_mutex_unlock(&s_lock);

  return ret;
}

// The channels of a band, or the one given if the country allows it
static size_t prv_freqs(enum pbl_net_wifi_band band, uint16_t freq_mhz,
                        uint16_t freqs[PBL_WIFI_CHANS_MAX]) {
  struct pbl_wifi_chan chans[PBL_WIFI_CHANS_MAX];
  const size_t num = pbl_wifi_get_channels(WIFI, chans);
  size_t n = 0U;

  for (size_t i = 0U; i < num; i++) {
    const bool is_5g = chans[i].freq_mhz >= BASE_5G_MHZ;

    if ((freq_mhz != 0U && chans[i].freq_mhz != freq_mhz) ||
        (band == PBL_NET_WIFI_BAND_2G4 && is_5g) || (band == PBL_NET_WIFI_BAND_5G && !is_5g)) {
      continue;
    }
    freqs[n++] = chans[i].freq_mhz;
  }

  return n;
}

static bool prv_ssid_valid(const char *ssid) {
  return ssid != nullptr && ssid[0] != '\0' && strlen(ssid) <= PBL_NET_WIFI_SSID_MAX;
}

int pbl_net_wifi_scan(const struct pbl_net_wifi_scan_params *params, pbl_net_wifi_scan_cb cb,
                      void *arg) {
  static const struct pbl_net_wifi_scan_params s_all;
  uint16_t freqs[PBL_WIFI_CHANS_MAX];
  struct pbl_wpa_scan scan = {0};
  int ret = 0;

  if (params == nullptr) {
    params = &s_all;
  }

  if (params->ssid != nullptr && !prv_ssid_valid(params->ssid)) {
    return -EINVAL;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (!s_started) {
    ret = -ENETDOWN;
    goto out;
  }

  if (params->band != PBL_NET_WIFI_BAND_ANY || params->freq_mhz != 0U) {
    scan.num_freqs = prv_freqs(params->band, params->freq_mhz, freqs);
    if (scan.num_freqs == 0U) {
      ret = -EINVAL;
      goto out;
    }
    scan.freqs_mhz = freqs;
  }
  scan.ssid = (const uint8_t *)params->ssid;
  scan.ssid_len = (params->ssid != nullptr) ? strlen(params->ssid) : 0U;
  scan.passive = params->passive;

  pbl_mutex_lock(&s_scan_lock, PBL_FOREVER);
  if (s_scan_cb != nullptr) {
    ret = -EBUSY;
  } else {
    s_scan_arg = arg;
    s_scan_cb = cb;
  }
  pbl_mutex_unlock(&s_scan_lock);

  if (ret == 0) {
    ret = pbl_wpa_scan(&scan);
    if (ret != 0) {
      pbl_mutex_lock(&s_scan_lock, PBL_FOREVER);
      s_scan_cb = nullptr;
      pbl_mutex_unlock(&s_scan_lock);
    }
  }

out:
  pbl_mutex_unlock(&s_lock);

  return ret;
}

int pbl_net_wifi_connect(const struct pbl_net_wifi_params *params) {
  uint16_t freqs[PBL_WIFI_CHANS_MAX];
  struct pbl_wpa_network net = {0};
  int ret = -ENETDOWN;

  if (!prv_ssid_valid(params->ssid) || params->auth > PBL_NET_WIFI_AUTH_OWE) {
    return -EINVAL;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (!s_started) {
    goto out;
  }

  if (params->band != PBL_NET_WIFI_BAND_ANY || params->freq_mhz != 0U) {
    net.num_freqs = prv_freqs(params->band, params->freq_mhz, freqs);
    if (net.num_freqs == 0U) {
      ret = -EINVAL;
      goto out;
    }
    net.freqs_mhz = freqs;
  }
  net.ssid = (const uint8_t *)params->ssid;
  net.ssid_len = strlen(params->ssid);
  net.passphrase = params->passphrase;
  net.auth = (enum pbl_wpa_auth)params->auth;
  net.bssid = params->bssid;
  net.hidden = params->hidden;

  ret = pbl_wpa_connect(&net);
  if (ret == 0) {
    pbl_mutex_lock(&s_status_lock, PBL_FOREVER);
    s_status = (struct pbl_net_wifi_status){
      .state = PBL_NET_WIFI_STATE_CONNECTING,
      .ssid_len = net.ssid_len,
    };
    memcpy(s_status.ssid, net.ssid, net.ssid_len);
    pbl_mutex_unlock(&s_status_lock);
    prv_event();
  }

out:
  pbl_mutex_unlock(&s_lock);

  return ret;
}

int pbl_net_wifi_disconnect(void) {
  int ret = -ENETDOWN;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (s_started) {
    ret = pbl_wpa_disconnect();
  }
  if (ret == 0) {
    prv_restore_country();
    pbl_mutex_lock(&s_status_lock, PBL_FOREVER);
    s_status = (struct pbl_net_wifi_status){.state = PBL_NET_WIFI_STATE_IDLE};
    pbl_mutex_unlock(&s_status_lock);
    prv_event();
  }

  pbl_mutex_unlock(&s_lock);

  return ret;
}

int pbl_net_wifi_get_status(struct pbl_net_wifi_status *status) {
  struct pbl_wifi_link link;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  pbl_mutex_lock(&s_status_lock, PBL_FOREVER);
  *status = s_status;
  pbl_mutex_unlock(&s_status_lock);

  if (status->state == PBL_NET_WIFI_STATE_CONNECTED && pbl_wifi_get_link(WIFI, &link) == 0) {
    status->rssi_dbm = link.rssi_dbm;
    status->tx_rate_kbps = link.tx_rate_kbps;
  }

  pbl_mutex_unlock(&s_lock);

  return 0;
}

int pbl_net_wifi_set_country(const char *country) {
  int ret;

  if (s_nif == nullptr) {
    return -ENODEV;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  pbl_mutex_lock(&s_country_lock, PBL_FOREVER);

  if (country == nullptr) {
    // Back to the default, once the network whose country holds is left
    s_country_set = false;
    if (s_country_adopted) {
      memcpy(s_country_prev, CONFIG_WIFI_COUNTRY, sizeof(s_country_prev));
      ret = 0;
    } else {
      ret = pbl_wifi_set_country(WIFI, CONFIG_WIFI_COUNTRY);
    }
  } else {
    ret = pbl_wifi_set_country(WIFI, country);
    if (ret == 0) {
      s_country_set = true;
      s_country_adopted = false;
    }
  }

  pbl_mutex_unlock(&s_country_lock);
  pbl_mutex_unlock(&s_lock);

  return ret;
}

int pbl_net_wifi_get_country(char country[3]) {
  if (s_nif == nullptr) {
    return -ENODEV;
  }

  pbl_wifi_get_country(WIFI, country);

  return 0;
}

int pbl_net_wifi_set_mac(const uint8_t *mac) {
  int ret;

  if (s_nif == nullptr) {
    return -ENODEV;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  ret = s_started ? -EBUSY : pbl_wifi_set_addr(WIFI, mac);
  pbl_mutex_unlock(&s_lock);

  return ret;
}

int pbl_net_wifi_set_power_save(bool enable) {
  int ret = 0;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (s_started) {
    ret = pbl_wifi_set_power_save(WIFI, enable);
  }
  if (ret == 0) {
    s_power_save = enable;
  }

  pbl_mutex_unlock(&s_lock);

  return ret;
}

int pbl_net_wifi_set_listen_interval(uint16_t beacons) {
  int ret = 0;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (s_started) {
    ret = pbl_wifi_set_listen_interval(WIFI, beacons);
  }
  if (ret == 0) {
    s_listen_interval = beacons;
  }

  pbl_mutex_unlock(&s_lock);

  return ret;
}
