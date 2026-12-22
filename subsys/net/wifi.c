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
#ifdef CONFIG_NET_WIFI_STORE
#include <pbl/fs/fs.h>
#endif
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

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

#define PASSPHRASE_MAX 64U
// Lengths WPA2 takes
#define PSK_MIN 8U
#define PSK_MAX 63U

#define STORE_REC    (1U + PBL_NET_WIFI_SSID_MAX + 1U + PASSPHRASE_MAX + 4U + 2U + 6U)
#define STORE_HIDDEN PBL_BIT(0)
#define STORE_BSSID  PBL_BIT(1)

struct prv_network {
  char ssid[PBL_NET_WIFI_SSID_MAX + 1];
  char passphrase[PASSPHRASE_MAX + 1];
  enum pbl_net_wifi_auth auth;
  enum pbl_net_wifi_band band;
  uint16_t freq_mhz;
  uint8_t bssid[6];
  bool has_bssid;
  bool has_passphrase;
  bool hidden;
};

static struct pbl_net__if *s_nif;
static PBL_MUTEX_DEFINE(s_lock);
static bool s_started;
static bool s_power_save;
static uint16_t s_listen_interval;
static int8_t s_signal_dbm = CONFIG_NET_WIFI_SIGNAL_THRESHOLD;
// Saved networks, the first one first
static struct prv_network s_networks[CONFIG_NET_WIFI_NETWORKS];
static size_t s_num_networks;
static bool s_networks_loaded;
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
#ifdef CONFIG_NET_WIFI_AP
// Stations of the access point with their port open, under the status lock
static uint8_t s_stations[CONFIG_NET_WIFI_AP_STATIONS][PBL_NET__MAC_LEN];
static size_t s_num_stations;
#endif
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

static void prv_load_once(void);
static int prv_join(const struct prv_network *nets, size_t num);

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

static void prv_signal(const struct pbl_wifi *wifi, bool low, int8_t rssi_dbm, void *arg) {
  pbl_wpa_report_signal(low, rssi_dbm);
}

static void prv_mgmt_sent(const struct pbl_wifi *wifi, const uint8_t *frame, size_t len, bool ack,
                          void *arg) {
  pbl_wpa_report_mgmt_sent(frame, len, ack);
}

static const struct pbl_wifi_callbacks s_wifi_callbacks = {
  .rx_ready = prv_rx_ready,
  .scan_result = prv_scan_result,
  .scan_done = prv_scan_done,
  .auth_required = prv_auth_required,
  .mgmt = prv_mgmt,
  .connected = prv_connected,
  .disconnected = prv_disconnected,
  .signal = prv_signal,
  .mgmt_sent = prv_mgmt_sent,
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
  memcpy(s_status.ssid, link->ssid, link->ssid_len);
  s_status.ssid_len = link->ssid_len;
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
  s_status.signal_low = false;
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

static void prv_wpa_signal(bool low, int8_t rssi_dbm, void *arg) {
  pbl_mutex_lock(&s_status_lock, PBL_FOREVER);
  s_status.signal_low = low;
  pbl_mutex_unlock(&s_status_lock);

  PBL_LOG_DBG("signal %s the threshold, %d dBm", low ? "below" : "above", rssi_dbm);
  prv_event();
}

static void prv_wpa_scan_done(void *arg) {
  prv_scan_end();
}

#ifdef CONFIG_NET_WIFI_AP
static void prv_wpa_ap(bool up, void *arg) {
  pbl_mutex_lock(&s_status_lock, PBL_FOREVER);
  if (!up) {
    s_num_stations = 0U;
    if (s_status.state == PBL_NET_WIFI_STATE_AP) {
      s_status.state = PBL_NET_WIFI_STATE_IDLE;
    }
  }
  pbl_mutex_unlock(&s_status_lock);

  PBL_LOG_DBG("access point %s", up ? "up" : "down");
  prv_link(up, PBL_NET_EVENT_WIFI);
}

static void prv_wpa_station(const uint8_t addr[PBL_WIFI_ADDR_LEN], bool joined, void *arg) {
  bool changed = false;
  size_t i;

  pbl_mutex_lock(&s_status_lock, PBL_FOREVER);
  for (i = 0U; i < s_num_stations; i++) {
    if (memcmp(s_stations[i], addr, PBL_NET__MAC_LEN) == 0) {
      break;
    }
  }
  if (joined && i == s_num_stations && i < PBL_ARRAY_SIZE(s_stations)) {
    memcpy(s_stations[s_num_stations++], addr, PBL_NET__MAC_LEN);
    changed = true;
  } else if (!joined && i < s_num_stations) {
    memmove(s_stations[i], s_stations[i + 1U], (s_num_stations - i - 1U) * PBL_NET__MAC_LEN);
    s_num_stations--;
    changed = true;
  }
  pbl_mutex_unlock(&s_status_lock);

  if (changed) {
    PBL_LOG_DBG("station %s", joined ? "joined" : "left");
    prv_event();
  }
}
#endif

static const struct pbl_wpa_callbacks s_wpa_callbacks = {
  .joined = prv_wpa_joined,
  .left = prv_wpa_left,
  .failed = prv_wpa_failed,
  .signal = prv_wpa_signal,
  .scan_done = prv_wpa_scan_done,
#ifdef CONFIG_NET_WIFI_AP
  .ap = prv_wpa_ap,
  .station = prv_wpa_station,
#endif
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

  ret = pbl_wpa_start(WIFI, s_signal_dbm, &s_wpa_callbacks, nullptr);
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

#ifdef CONFIG_NET_WIFI_AUTOCONNECT
  prv_load_once();
  if (s_num_networks > 0U && prv_join(s_networks, s_num_networks) != 0) {
    PBL_LOG_WRN("saved networks not joined");
  }
#endif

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

// Whether the security takes the passphrase, or none
static bool prv_passphrase_valid(const char *passphrase, enum pbl_net_wifi_auth auth) {
  size_t len;

  if (passphrase == nullptr) {
    return auth == PBL_NET_WIFI_AUTH_AUTO || auth == PBL_NET_WIFI_AUTH_OWE;
  }

  len = strlen(passphrase);
  switch (auth) {
    case PBL_NET_WIFI_AUTH_WPA2:
      return len >= PSK_MIN && len <= PSK_MAX;
    case PBL_NET_WIFI_AUTH_AUTO:
    case PBL_NET_WIFI_AUTH_WPA3:
      return len > 0U && len <= PASSPHRASE_MAX;
    default:
      return false;
  }
}

static int prv_network_from_params(const struct pbl_net_wifi_params *params,
                                   struct prv_network *net) {
  if (!prv_ssid_valid(params->ssid) || params->band > PBL_NET_WIFI_BAND_5G ||
      !prv_passphrase_valid(params->passphrase, params->auth)) {
    return -EINVAL;
  }

  *net = (struct prv_network){
    .auth = params->auth,
    .band = params->band,
    .freq_mhz = params->freq_mhz,
    .has_bssid = params->bssid != nullptr,
    .has_passphrase = params->passphrase != nullptr,
    .hidden = params->hidden,
  };
  strcpy(net->ssid, params->ssid);
  if (params->passphrase != nullptr) {
    strcpy(net->passphrase, params->passphrase);
  }
  if (params->bssid != nullptr) {
    memcpy(net->bssid, params->bssid, sizeof(net->bssid));
  }

  return 0;
}

#ifdef CONFIG_NET_WIFI_STORE
static void prv_load(void) {
  static uint8_t buf[1U + CONFIG_NET_WIFI_NETWORKS * STORE_REC];
  struct pbl_fs_file file;
  ssize_t len;
  size_t n;

  if (pbl_fs_open(&file, CONFIG_NET_WIFI_STORE_FILE, PBL_FS_O_READ) != 0) {
    return;
  }
  len = pbl_fs_read(&file, buf, sizeof(buf));
  (void)pbl_fs_close(&file);
  if (len <= 0) {
    return;
  }

  n = buf[0];
  if (n > CONFIG_NET_WIFI_NETWORKS || (size_t)len < 1U + n * STORE_REC) {
    PBL_LOG_WRN("saved networks unreadable");
    return;
  }

  for (size_t i = 0U; i < n; i++) {
    const uint8_t *r = &buf[1U + i * STORE_REC];
    const uint8_t *pass = &r[1U + PBL_NET_WIFI_SSID_MAX];
    const uint8_t *opt = &pass[1U + PASSPHRASE_MAX];
    struct prv_network *net = &s_networks[i];

    if (r[0] == 0U || r[0] > PBL_NET_WIFI_SSID_MAX || pass[0] > PASSPHRASE_MAX + 1U ||
        opt[0] > PBL_NET_WIFI_AUTH_OWE || opt[2] > PBL_NET_WIFI_BAND_5G) {
      PBL_LOG_WRN("saved networks unreadable");
      return;
    }
    *net = (struct prv_network){
      .auth = (enum pbl_net_wifi_auth)opt[0],
      .hidden = (opt[1] & STORE_HIDDEN) != 0U,
      .has_bssid = (opt[1] & STORE_BSSID) != 0U,
      .band = (enum pbl_net_wifi_band)opt[2],
      .freq_mhz = pbl_get_le16(&opt[4]),
      // The length of the passphrase plus one, or 0 for none
      .has_passphrase = pass[0] != 0U,
    };
    memcpy(net->ssid, &r[1], r[0]);
    if (pass[0] != 0U) {
      memcpy(net->passphrase, &pass[1], pass[0] - 1U);
    }
    memcpy(net->bssid, &opt[6], sizeof(net->bssid));
  }
  s_num_networks = n;
}

static int prv_store(void) {
  static uint8_t buf[1U + CONFIG_NET_WIFI_NETWORKS * STORE_REC];
  const size_t len = 1U + s_num_networks * STORE_REC;
  struct pbl_fs_file file;
  ssize_t written;
  int ret;

  memset(buf, 0, sizeof(buf));
  buf[0] = (uint8_t)s_num_networks;
  for (size_t i = 0U; i < s_num_networks; i++) {
    const struct prv_network *net = &s_networks[i];
    uint8_t *r = &buf[1U + i * STORE_REC];
    uint8_t *pass = &r[1U + PBL_NET_WIFI_SSID_MAX];
    uint8_t *opt = &pass[1U + PASSPHRASE_MAX];

    r[0] = (uint8_t)strlen(net->ssid);
    memcpy(&r[1], net->ssid, r[0]);
    if (net->has_passphrase) {
      pass[0] = (uint8_t)(strlen(net->passphrase) + 1U);
      memcpy(&pass[1], net->passphrase, pass[0] - 1U);
    }
    opt[0] = (uint8_t)net->auth;
    opt[1] = (net->hidden ? STORE_HIDDEN : 0U) | (net->has_bssid ? STORE_BSSID : 0U);
    opt[2] = (uint8_t)net->band;
    pbl_put_le16(net->freq_mhz, &opt[4]);
    memcpy(&opt[6], net->bssid, sizeof(net->bssid));
  }

  // Whole, or not at all
  ret = pbl_fs_open(&file, CONFIG_NET_WIFI_STORE_FILE, PBL_FS_O_CREATE | PBL_FS_O_REPLACE);
  if (ret != 0) {
    return ret;
  }
  ret = pbl_fs_truncate(&file, (off_t)len);
  if (ret == 0) {
    written = pbl_fs_write(&file, buf, len);
    ret = (written == (ssize_t)len) ? 0 : ((written < 0) ? (int)written : -ENOSPC);
  }
  if (ret != 0) {
    (void)pbl_fs_discard(&file);
    return ret;
  }

  return pbl_fs_close(&file);
}
#else
static void prv_load(void) {
}

static int prv_store(void) {
  return 0;
}
#endif

static void prv_load_once(void) {
  if (!s_networks_loaded) {
    prv_load();
    s_networks_loaded = true;
  }
}

// Hands the networks to the supplicant, but those on channels the country does not allow, with
// s_lock held and started
static int prv_join(const struct prv_network *nets, size_t num) {
  static uint16_t freqs[CONFIG_NET_WIFI_NETWORKS][PBL_WIFI_CHANS_MAX];
  static struct pbl_wpa_network wpa[CONFIG_NET_WIFI_NETWORKS];
  size_t n = 0U;
  int ret;

  prv_restore_country();

  for (size_t i = 0U; i < num; i++) {
    const struct prv_network *net = &nets[i];

    wpa[n] = (struct pbl_wpa_network){
      .ssid = (const uint8_t *)net->ssid,
      .ssid_len = strlen(net->ssid),
      .passphrase = net->has_passphrase ? net->passphrase : nullptr,
      .auth = (enum pbl_wpa_auth)net->auth,
      .bssid = net->has_bssid ? net->bssid : nullptr,
      .hidden = net->hidden,
    };
    if (net->band != PBL_NET_WIFI_BAND_ANY || net->freq_mhz != 0U) {
      wpa[n].num_freqs = prv_freqs(net->band, net->freq_mhz, freqs[n]);
      if (wpa[n].num_freqs == 0U) {
        continue;
      }
      wpa[n].freqs_mhz = freqs[n];
    }
    n++;
  }
  if (n == 0U) {
    return -EINVAL;
  }

  ret = pbl_wpa_set_networks(wpa, n);
  if (ret == 0) {
    pbl_mutex_lock(&s_status_lock, PBL_FOREVER);
    s_status = (struct pbl_net_wifi_status){.state = PBL_NET_WIFI_STATE_CONNECTING};
    if (n == 1U) {
      s_status.ssid_len = wpa[0].ssid_len;
      memcpy(s_status.ssid, wpa[0].ssid, wpa[0].ssid_len);
    }
    pbl_mutex_unlock(&s_status_lock);
    prv_event();
  }

  return ret;
}

int pbl_net_wifi_connect(const struct pbl_net_wifi_params *params) {
  struct prv_network net;
  int ret = 0;

  if (params != nullptr) {
    ret = prv_network_from_params(params, &net);
    if (ret != 0) {
      return ret;
    }
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (!s_started) {
    ret = -ENETDOWN;
  } else if (params != nullptr) {
    ret = prv_join(&net, 1U);
  } else {
    prv_load_once();
    ret = (s_num_networks > 0U) ? prv_join(s_networks, s_num_networks) : -ENOENT;
  }

  pbl_mutex_unlock(&s_lock);

  return ret;
}

int pbl_net_wifi_add_network(const struct pbl_net_wifi_params *params) {
  struct prv_network net;
  size_t i;
  int ret;

  ret = prv_network_from_params(params, &net);
  if (ret != 0) {
    return ret;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  prv_load_once();
  for (i = 0U; i < s_num_networks && strcmp(s_networks[i].ssid, net.ssid) != 0; i++) {
  }
  if (i == CONFIG_NET_WIFI_NETWORKS) {
    ret = -ENOMEM;
  } else {
    s_networks[i] = net;
    if (i == s_num_networks) {
      s_num_networks++;
    }
    ret = prv_store();
  }

  pbl_mutex_unlock(&s_lock);

  return ret;
}

int pbl_net_wifi_remove_network(const char *ssid) {
  size_t i;
  int ret = -ENOENT;

  if (ssid == nullptr) {
    return -EINVAL;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  prv_load_once();
  for (i = 0U; i < s_num_networks && strcmp(s_networks[i].ssid, ssid) != 0; i++) {
  }
  if (i < s_num_networks) {
    memmove(&s_networks[i], &s_networks[i + 1U], (s_num_networks - i - 1U) * sizeof(s_networks[0]));
    s_num_networks--;
    memset(&s_networks[s_num_networks], 0, sizeof(s_networks[0]));
    ret = prv_store();
  }

  pbl_mutex_unlock(&s_lock);

  return ret;
}

size_t pbl_net_wifi_get_networks(struct pbl_net_wifi_network *networks, size_t max) {
  size_t n;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  prv_load_once();
  n = s_num_networks;
  for (size_t i = 0U; i < n && i < max; i++) {
    networks[i] = (struct pbl_net_wifi_network){
      .auth = s_networks[i].auth,
      .has_passphrase = s_networks[i].has_passphrase,
    };
    strcpy(networks[i].ssid, s_networks[i].ssid);
  }

  pbl_mutex_unlock(&s_lock);

  return n;
}

int pbl_net_wifi_set_signal_threshold(int8_t dbm) {
  int ret = 0;

  if (dbm >= 0) {
    return -EINVAL;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (s_started) {
    ret = pbl_wpa_set_signal_threshold(dbm);
  }
  if (ret == 0) {
    s_signal_dbm = dbm;
    // Told again if still below
    pbl_mutex_lock(&s_status_lock, PBL_FOREVER);
    s_status.signal_low = false;
    pbl_mutex_unlock(&s_status_lock);
  }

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

#ifdef CONFIG_NET_WIFI_AP
// The channel given, or the first of 2.4 GHz the country lets an access point start on
static uint16_t prv_ap_freq(uint16_t freq_mhz) {
  struct pbl_wifi_chan chans[PBL_WIFI_CHANS_MAX];
  const size_t num = pbl_wifi_get_channels(WIFI, chans);

  for (size_t i = 0U; i < num; i++) {
    if (!chans[i].passive &&
        (chans[i].freq_mhz == freq_mhz || (freq_mhz == 0U && chans[i].freq_mhz < BASE_5G_MHZ))) {
      return chans[i].freq_mhz;
    }
  }

  return 0U;
}

static enum pbl_net_wifi_security prv_ap_security(const struct pbl_net_wifi_ap_params *params) {
  if (params->passphrase == nullptr) {
    return PBL_NET_WIFI_SECURITY_OPEN;
  }

  switch (params->auth) {
    case PBL_NET_WIFI_AUTH_WPA2:
      return PBL_NET_WIFI_SECURITY_WPA2_PSK;
    case PBL_NET_WIFI_AUTH_WPA3:
      return PBL_NET_WIFI_SECURITY_WPA3_SAE;
    default:
      return PBL_NET_WIFI_SECURITY_WPA2_WPA3;
  }
}

int pbl_net_wifi_ap_start(const struct pbl_net_wifi_ap_params *params) {
  struct pbl_wpa_ap ap = {
    .ssid = (const uint8_t *)params->ssid,
    .passphrase = params->passphrase,
    .auth = (enum pbl_wpa_auth)params->auth,
    .hidden = params->hidden,
    .max_stations = CONFIG_NET_WIFI_AP_STATIONS,
  };
  int ret;

  if (!prv_ssid_valid(params->ssid) ||
      (params->passphrase != nullptr && strlen(params->passphrase) > PASSPHRASE_MAX)) {
    return -EINVAL;
  }
  ap.ssid_len = strlen(params->ssid);

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (!s_started) {
    ret = -ENETDOWN;
    goto out;
  }

  prv_restore_country();
  ap.freq_mhz = prv_ap_freq(params->freq_mhz);
  if (ap.freq_mhz == 0U) {
    ret = -EINVAL;
    goto out;
  }

  ret = pbl_wpa_start_ap(&ap);
  if (ret != 0) {
    goto out;
  }

  pbl_mutex_lock(&s_status_lock, PBL_FOREVER);
  s_status = (struct pbl_net_wifi_status){
    .state = PBL_NET_WIFI_STATE_AP,
    .ssid_len = ap.ssid_len,
    .freq_mhz = ap.freq_mhz,
    .security = prv_ap_security(params),
    .mfp = params->auth == PBL_NET_WIFI_AUTH_WPA3,
  };
  memcpy(s_status.ssid, params->ssid, ap.ssid_len);
  memcpy(s_status.bssid, s_nif->mac, sizeof(s_status.bssid));
  pbl_mutex_unlock(&s_status_lock);
  prv_event();

out:
  pbl_mutex_unlock(&s_lock);

  return ret;
}

int pbl_net_wifi_ap_stop(void) {
  int ret = -EALREADY;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (s_started) {
    ret = pbl_wpa_stop_ap();
  }
  pbl_mutex_unlock(&s_lock);

  return ret;
}

size_t pbl_net_wifi_ap_get_stations(uint8_t (*addrs)[6], size_t max) {
  size_t num;

  pbl_mutex_lock(&s_status_lock, PBL_FOREVER);
  num = s_num_stations;
  memcpy(addrs, s_stations, PBL_MIN(num, max) * PBL_NET__MAC_LEN);
  pbl_mutex_unlock(&s_status_lock);

  return num;
}
#endif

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
