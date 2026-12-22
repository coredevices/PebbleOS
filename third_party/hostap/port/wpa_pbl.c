/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "eloop_pbl.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>

#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/thread.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <pbl_wpa.h>

// clang-format off
#include "includes.h"

#include "common.h"
#include "common/ieee802_11_defs.h"
#include "common/wpa_common.h"
#include "drivers/driver.h"
#include "eloop.h"
#include "l2_packet/l2_packet.h"

#include "ap/hostapd.h"
#include "ap/hw_features.h"
#include "ap/sta_info.h"
#include "rsn_supp/wpa.h"

#include "../wpa_supplicant/config.h"
#include "../wpa_supplicant/wpa_supplicant_i.h"
#include "../wpa_supplicant/ap.h"
#include "../wpa_supplicant/bss.h"
#include "../wpa_supplicant/scan.h"
// clang-format on

#define IFNAME         "wlan0"
#define SCAN_TIMEOUT_S 15U
#define ETH_HDR_LEN    14U
#define PASSPHRASE_MIN 8U
#define PASSPHRASE_MAX 63U
#define SAE_GROUP      19
// Below the threshold, a scan for a better access point every 30 s, above it once a day
#define BGSCAN_FMT "simple:30:%d:86400"
// A key of the configuration with the longest value it is given here
#define CONFIG_STR_MAX (PBL_WIFI_CHANS_MAX * 5U + 1U)
#define BAND_5G_MHZ    5000U
#define AP_BEACON_INT  100
#define AP_DTIM        2

static_assert(PBL_WIFI_SSID_MAX == SSID_MAX_LEN);
static_assert(PBL_WIFI_ADDR_LEN == ETH_ALEN);

enum prv_event_type {
  PRV_EVENT_SCAN_DONE,
  PRV_EVENT_AUTH_REQUIRED,
  PRV_EVENT_SIGNAL,
  PRV_EVENT_MGMT,
  PRV_EVENT_MGMT_SENT,
  PRV_EVENT_CONNECTED,
  PRV_EVENT_DISCONNECTED,
  PRV_EVENT_RX,
};

struct prv_event {
  enum prv_event_type type;
  int status;
  uint16_t code;
  uint16_t freq_mhz;
  uint8_t addr[ETH_ALEN];
  // Of the data, the information elements of the association request, before the response ones
  size_t req_len;
  size_t len;
  uint8_t data[];
};

// A call made on the event loop for another thread, which waits for it
struct prv_call {
  int (*fn)(struct prv_call *call);
  const struct pbl_wpa_network *networks;
  size_t num_networks;
  int8_t signal_dbm;
  const struct pbl_wpa_scan *scan;
  const struct pbl_wpa_ap *ap;
  int ret;
  struct pbl_sem done;
};

struct l2_packet_data {
  void (*rx_callback)(void *ctx, const u8 *src_addr, const u8 *buf, size_t len);
  void *rx_callback_ctx;
  unsigned short protocol;
  int l2_hdr;
};

struct prv_state {
  const struct pbl_wifi *wifi;
  const struct pbl_wpa_callbacks *cb;
  void *arg;
  void *ctx;
  struct wpa_global *global;
  struct wpa_supplicant *wpa_s;
  struct l2_packet_data *l2;
  struct pbl_mutex lock;
  struct wpa_scan_res *results[CONFIG_WPA_SUPPLICANT_SCAN_RESULTS];
  size_t num_results;
  uint8_t addr[ETH_ALEN];
  uint8_t bssid[ETH_ALEN];
  uint8_t ssid[SSID_MAX_LEN];
  size_t ssid_len;
  uint16_t freq_mhz;
  u8 *sent;
  size_t sent_len;
  bool associated;
  bool link;
  // Running an access point, which sends beacons once up
  bool ap;
  bool ap_up;
  // A network is wanted
  bool wanted;
  bool thread_started;
};

static struct prv_state s_state = {.lock = PBL_MUTEX_INITIALIZER};
static struct pbl_thread s_thread;
PBL_THREAD_STACK_DEFINE(s_stack, CONFIG_WPA_SUPPLICANT_STACK_SIZE);

static void prv_drop_results(struct prv_state *s) {
  pbl_mutex_lock(&s->lock, PBL_FOREVER);
  for (size_t i = 0U; i < s->num_results; i++) {
    os_free(s->results[i]);
  }
  s->num_results = 0U;
  pbl_mutex_unlock(&s->lock);
}

static enum pbl_wifi_security prv_security(const struct wpa_supplicant *wpa_s) {
  switch (wpa_s->key_mgmt) {
    case WPA_KEY_MGMT_NONE:
      return PBL_WIFI_SECURITY_OPEN;
    case WPA_KEY_MGMT_OWE:
      return PBL_WIFI_SECURITY_OWE;
    case WPA_KEY_MGMT_SAE:
    case WPA_KEY_MGMT_SAE_EXT_KEY:
      return PBL_WIFI_SECURITY_WPA3_SAE;
    case WPA_KEY_MGMT_PSK:
    case WPA_KEY_MGMT_PSK_SHA256:
      return (wpa_s->wpa_proto == WPA_PROTO_WPA) ? PBL_WIFI_SECURITY_WPA_PSK
                                                 : PBL_WIFI_SECURITY_WPA2_PSK;
    default:
      return PBL_WIFI_SECURITY_UNKNOWN;
  }
}

// The country element starts with the code, then the environment
static void prv_get_country(struct wpa_supplicant *wpa_s, char country[2]) {
  const u8 *ie = (wpa_s->current_bss != nullptr)
                     ? wpa_bss_get_ie(wpa_s->current_bss, WLAN_EID_COUNTRY)
                     : nullptr;

  if (ie != nullptr && ie[1] >= 2U && ie[2] >= 'A' && ie[2] <= 'Z' && ie[3] >= 'A' &&
      ie[3] <= 'Z') {
    country[0] = (char)ie[2];
    country[1] = (char)ie[3];
  }
}

static void prv_set_link(struct prv_state *s, bool up) {
  if (s->link == up) {
    return;
  }

  s->link = up;
  if (s->cb == nullptr) {
    return;
  }

  if (up && s->cb->joined != nullptr) {
    struct pbl_wpa_link link = {
      .ssid_len = s->ssid_len,
      .freq_mhz = s->freq_mhz,
      .security = prv_security(s->wpa_s),
      .mfp = wpa_sm_pmf_enabled(s->wpa_s->wpa) != 0,
    };

    os_memcpy(link.ssid, s->ssid, s->ssid_len);
    os_memcpy(link.bssid, s->bssid, ETH_ALEN);
    prv_get_country(s->wpa_s, link.country);
    s->cb->joined(&link, s->arg);
  } else if (!up && s->cb->left != nullptr) {
    s->cb->left(s->arg);
  }
}

static void prv_failed(struct prv_state *s, enum pbl_wpa_failure failure, uint16_t code) {
  if (s->wanted && s->cb != nullptr && s->cb->failed != nullptr) {
    s->cb->failed(failure, code, s->arg);
  }
}

// Whether the passphrase is the likely reason the connection did not go through: the access
// point declined the confirmation of the WPA3 authentication, or left in the key handshake
static bool prv_auth_failed(const struct wpa_supplicant *wpa_s) {
  if (wpa_key_mgmt_sae(wpa_s->key_mgmt)) {
    return wpa_s->sme.sae.state == SAE_CONFIRMED;
  }

  return wpa_s->wpa_state == WPA_4WAY_HANDSHAKE && wpa_key_mgmt_wpa_psk(wpa_s->key_mgmt);
}

// After a scan, whether the network wanted is still not being joined, as no access point of it
// was found: neither when it is held back after failures nor when a scan of its own is wanted
static bool prv_not_found(struct wpa_supplicant *wpa_s) {
  if (wpa_s->conf->ssid == nullptr || wpa_s->wpa_state > WPA_SCANNING ||
      wpa_s->connect_work != nullptr || radio_work_pending(wpa_s, "connect")) {
    return false;
  }

  for (const struct wpa_ssid *ssid = wpa_s->conf->ssid; ssid != nullptr; ssid = ssid->next) {
    if (ssid->disabled_until.sec != 0) {
      return false;
    }
  }

  return true;
}

static void prv_scan_ended(struct prv_state *s) {
  if (s->cb != nullptr && s->cb->scan_done != nullptr) {
    s->cb->scan_done(s->arg);
  }
}

static void prv_scan_timeout(void *eloop_ctx, void *timeout_ctx) {
  struct prv_state *s = eloop_ctx;

  wpa_supplicant_event(s->ctx, EVENT_SCAN_RESULTS, nullptr);
  prv_scan_ended(s);
}

static void prv_handle_event(void *ctx) {
  struct prv_event *ev = ctx;
  struct prv_state *s = &s_state;
  union wpa_event_data data;

  os_memset(&data, 0, sizeof(data));

  if (s->wpa_s == nullptr) {
    os_free(ev);
    return;
  }

  switch (ev->type) {
    case PRV_EVENT_SCAN_DONE:
      eloop_cancel_timeout(prv_scan_timeout, s, nullptr);
      data.scan_info.aborted = ev->status != 0;
      wpa_supplicant_event(s->ctx, EVENT_SCAN_RESULTS, &data);
      if (ev->status == 0 && prv_not_found(s->wpa_s)) {
        prv_failed(s, PBL_WPA_FAILURE_NOT_FOUND, 0U);
      }
      prv_scan_ended(s);
      break;
    case PRV_EVENT_AUTH_REQUIRED:
      data.external_auth.action = EXT_AUTH_START;
      data.external_auth.bssid = ev->addr;
      data.external_auth.ssid = s->ssid;
      data.external_auth.ssid_len = s->ssid_len;
      data.external_auth.key_mgmt_suite = RSN_AUTH_KEY_MGMT_SAE;
      wpa_supplicant_event(s->ctx, EVENT_EXTERNAL_AUTH, &data);
      break;
    case PRV_EVENT_SIGNAL:
      data.signal_change.above_threshold = ev->status == 0;
      data.signal_change.data.signal = (int8_t)ev->code;
      data.signal_change.current_noise = WPA_INVALID_NOISE;
      wpa_supplicant_event(s->ctx, EVENT_SIGNAL_CHANGE, &data);
      if (s->cb != nullptr && s->cb->signal != nullptr) {
        s->cb->signal(ev->status != 0, (int8_t)ev->code, s->arg);
      }
      break;
    case PRV_EVENT_MGMT: {
      const uint16_t stype = WLAN_FC_GET_STYPE(WPA_GET_LE16(ev->data));

      // A station takes the authentication frames of WPA3 and the action frames
      if (!s->ap && stype != WLAN_FC_STYPE_AUTH && stype != WLAN_FC_STYPE_ACTION) {
        break;
      }
      data.rx_mgmt.frame = ev->data;
      data.rx_mgmt.frame_len = ev->len;
      data.rx_mgmt.freq = s->freq_mhz;
      wpa_supplicant_event(s->ctx, EVENT_RX_MGMT, &data);
      break;
    }
    case PRV_EVENT_MGMT_SENT: {
      const struct ieee80211_hdr *hdr = (const struct ieee80211_hdr *)ev->data;
      const uint16_t fc = le_to_host16(hdr->frame_control);

      // A station takes them as sent once given
      if (!s->ap) {
        break;
      }
      data.tx_status.type = WLAN_FC_GET_TYPE(fc);
      data.tx_status.stype = WLAN_FC_GET_STYPE(fc);
      data.tx_status.dst = hdr->addr1;
      data.tx_status.data = ev->data;
      data.tx_status.data_len = ev->len;
      data.tx_status.ack = ev->status;
      wpa_supplicant_event(s->ctx, EVENT_TX_STATUS, &data);
      break;
    }
    case PRV_EVENT_CONNECTED:
      data.assoc_info.req_ies = ev->data;
      data.assoc_info.req_ies_len = ev->req_len;
      data.assoc_info.resp_ies = &ev->data[ev->req_len];
      data.assoc_info.resp_ies_len = ev->len - ev->req_len;
      if (ev->status == 0) {
        os_memcpy(s->bssid, ev->addr, ETH_ALEN);
        s->freq_mhz = ev->freq_mhz;
        s->associated = true;
        data.assoc_info.addr = ev->addr;
        data.assoc_info.freq = ev->freq_mhz;
        wpa_supplicant_event(s->ctx, EVENT_ASSOC, &data);
      } else {
        const bool auth = prv_auth_failed(s->wpa_s);

        data.assoc_reject.bssid = s->wpa_s->pending_bssid;
        data.assoc_reject.status_code = ev->code;
        wpa_supplicant_event(s->ctx, EVENT_ASSOC_REJECT, &data);
        prv_failed(s, auth ? PBL_WPA_FAILURE_AUTH : PBL_WPA_FAILURE_REJECTED, ev->code);
      }
      break;
    case PRV_EVENT_DISCONNECTED: {
      const bool auth = prv_auth_failed(s->wpa_s);
      const bool was = s->associated;

      s->associated = false;
      prv_set_link(s, false);
      data.deauth_info.addr = s->bssid;
      data.deauth_info.reason_code = ev->code;
      wpa_supplicant_event(s->ctx, EVENT_DEAUTH, &data);
      if (was) {
        prv_failed(s, auth ? PBL_WPA_FAILURE_AUTH : PBL_WPA_FAILURE_LOST, ev->code);
      }
      break;
    }
    case PRV_EVENT_RX:
      if (s->l2 != nullptr) {
        s->l2->rx_callback(s->l2->rx_callback_ctx, ev->addr, ev->data, ev->len);
      }
      break;
  }

  os_free(ev);
}

static struct prv_event *prv_new_event(enum prv_event_type type, const uint8_t *addr, size_t len) {
  struct prv_event *ev = os_zalloc(sizeof(*ev) + len);

  if (ev == nullptr) {
    return nullptr;
  }

  ev->type = type;
  ev->len = len;
  if (addr != nullptr) {
    os_memcpy(ev->addr, addr, ETH_ALEN);
  }

  return ev;
}

static void prv_send_event(struct prv_event *ev) {
  if (ev != nullptr && eloop_pbl_post(prv_handle_event, ev) != 0) {
    os_free(ev);
  }
}

static void prv_post_event(enum prv_event_type type, int status, uint16_t code, const uint8_t *addr,
                           const void *data, size_t len) {
  struct prv_event *ev = prv_new_event(type, addr, len);

  if (ev == nullptr) {
    return;
  }

  ev->status = status;
  ev->code = code;
  if (len != 0U) {
    os_memcpy(ev->data, data, len);
  }

  prv_send_event(ev);
}

void pbl_wpa_report_scan_result(const struct pbl_wifi_bss *bss) {
  struct prv_state *s = &s_state;
  struct wpa_scan_res *res;

  res = os_zalloc(sizeof(*res) + bss->ies_len);
  if (res == nullptr) {
    return;
  }

  res->flags = WPA_SCAN_LEVEL_DBM | WPA_SCAN_QUAL_INVALID | WPA_SCAN_NOISE_INVALID;
  os_memcpy(res->bssid, bss->bssid, ETH_ALEN);
  res->freq = bss->freq_mhz;
  res->caps = bss->capability;
  res->level = bss->rssi_dbm;
  res->ie_len = bss->ies_len;
  os_memcpy(res + 1, bss->ies, bss->ies_len);

  pbl_mutex_lock(&s->lock, PBL_FOREVER);
  for (size_t i = 0U; i < s->num_results; i++) {
    if (os_memcmp(s->results[i]->bssid, res->bssid, ETH_ALEN) == 0) {
      os_free(s->results[i]);
      s->results[i] = res;
      res = nullptr;
      break;
    }
  }
  if (res != nullptr && s->num_results < PBL_ARRAY_SIZE(s->results)) {
    s->results[s->num_results++] = res;
    res = nullptr;
  }
  pbl_mutex_unlock(&s->lock);

  os_free(res);
}

void pbl_wpa_report_scan_done(int status) {
  prv_post_event(PRV_EVENT_SCAN_DONE, status, 0U, nullptr, nullptr, 0U);
}

void pbl_wpa_report_auth_required(const uint8_t bssid[PBL_WIFI_ADDR_LEN]) {
  prv_post_event(PRV_EVENT_AUTH_REQUIRED, 0, 0U, bssid, nullptr, 0U);
}

void pbl_wpa_report_signal(bool low, int8_t rssi_dbm) {
  prv_post_event(PRV_EVENT_SIGNAL, low ? 1 : 0, (uint16_t)(uint8_t)rssi_dbm, nullptr, nullptr, 0U);
}

static bool prv_is_mgmt(const uint8_t *frame, size_t len) {
  return len >= IEEE80211_HDRLEN && WLAN_FC_GET_TYPE(WPA_GET_LE16(frame)) == WLAN_FC_TYPE_MGMT;
}

void pbl_wpa_report_mgmt(const uint8_t *frame, size_t len) {
  if (prv_is_mgmt(frame, len)) {
    prv_post_event(PRV_EVENT_MGMT, 0, 0U, nullptr, frame, len);
  }
}

void pbl_wpa_report_mgmt_sent(const uint8_t *frame, size_t len, bool ack) {
  if (prv_is_mgmt(frame, len)) {
    prv_post_event(PRV_EVENT_MGMT_SENT, ack ? 1 : 0, 0U, nullptr, frame, len);
  }
}

void pbl_wpa_report_connected(const struct pbl_wifi_connect_result *result) {
  struct prv_event *ev =
      prv_new_event(PRV_EVENT_CONNECTED, result->bssid, result->req_ies_len + result->resp_ies_len);

  if (ev == nullptr) {
    return;
  }

  ev->status = (result->status == 0U) ? 0 : -ECONNREFUSED;
  ev->code = result->status;
  ev->freq_mhz = result->freq_mhz;
  ev->req_len = result->req_ies_len;
  if (result->req_ies_len != 0U) {
    os_memcpy(ev->data, result->req_ies, result->req_ies_len);
  }
  if (result->resp_ies_len != 0U) {
    os_memcpy(&ev->data[result->req_ies_len], result->resp_ies, result->resp_ies_len);
  }

  prv_send_event(ev);
}

void pbl_wpa_report_disconnected(uint16_t reason) {
  prv_post_event(PRV_EVENT_DISCONNECTED, 0, reason, nullptr, nullptr, 0U);
}

void pbl_wpa_input(const uint8_t src[PBL_WIFI_ADDR_LEN], const void *data, size_t len) {
  prv_post_event(PRV_EVENT_RX, 0, 0U, src, data, len);
}

static void *prv_drv_init(void *ctx, const char *ifname) {
  struct prv_state *s = &s_state;

  s->ctx = ctx;
  s->associated = false;
  s->ap = false;
  s->ap_up = false;
  if (pbl_wifi_get_addr(s->wifi, s->addr) != 0) {
    return nullptr;
  }

  return s;
}

// Taken as acknowledged once given to the controller: a transition to another access point
// waits for the response accepting it to have gone
static void prv_action_sent(void *eloop_ctx, void *user_ctx) {
  struct prv_state *s = eloop_ctx;
  u8 *frame = s->sent;
  const struct ieee80211_hdr *hdr = (const struct ieee80211_hdr *)frame;
  union wpa_event_data data = {0};

  // The supplicant may send the next one from the event
  s->sent = nullptr;

  data.tx_status.type = WLAN_FC_TYPE_MGMT;
  data.tx_status.stype = WLAN_FC_STYPE_ACTION;
  data.tx_status.dst = hdr->addr1;
  data.tx_status.data = frame;
  data.tx_status.data_len = s->sent_len;
  data.tx_status.ack = 1;
  wpa_supplicant_event(s->ctx, EVENT_TX_STATUS, &data);

  os_free(frame);
}

static void prv_drop_sent(struct prv_state *s) {
  eloop_cancel_timeout(prv_action_sent, s, nullptr);
  os_free(s->sent);
  s->sent = nullptr;
}

static void prv_drv_deinit(void *priv) {
  struct prv_state *s = priv;

  eloop_cancel_timeout(prv_scan_timeout, s, nullptr);
  prv_drop_sent(s);
  prv_drop_results(s);
  s->ctx = nullptr;
}

static const u8 *prv_drv_get_mac_addr(void *priv) {
  struct prv_state *s = priv;

  return s->addr;
}

static int prv_drv_get_bssid(void *priv, u8 *bssid) {
  struct prv_state *s = priv;

  if (s->associated) {
    os_memcpy(bssid, s->bssid, ETH_ALEN);
  } else {
    os_memset(bssid, 0, ETH_ALEN);
  }

  return 0;
}

static int prv_drv_get_ssid(void *priv, u8 *ssid) {
  struct prv_state *s = priv;

  if (!s->associated) {
    return 0;
  }

  os_memcpy(ssid, s->ssid, s->ssid_len);

  return (int)s->ssid_len;
}

static int prv_drv_get_capa(void *priv, struct wpa_driver_capa *capa) {
  os_memset(capa, 0, sizeof(*capa));
  capa->key_mgmt = WPA_DRIVER_CAPA_KEY_MGMT_WPA | WPA_DRIVER_CAPA_KEY_MGMT_WPA2 |
                   WPA_DRIVER_CAPA_KEY_MGMT_WPA_PSK | WPA_DRIVER_CAPA_KEY_MGMT_WPA2_PSK |
                   WPA_DRIVER_CAPA_KEY_MGMT_PSK_SHA256 | WPA_DRIVER_CAPA_KEY_MGMT_SAE |
                   WPA_DRIVER_CAPA_KEY_MGMT_OWE;
  capa->enc = WPA_DRIVER_CAPA_ENC_CCMP | WPA_DRIVER_CAPA_ENC_BIP;
  capa->auth = WPA_DRIVER_AUTH_OPEN;
  // The controller authenticates with WPA3 networks by the frames the supplicant gives it
  capa->flags = WPA_DRIVER_FLAGS_SAE;
#ifdef CONFIG_AP
  capa->flags |= WPA_DRIVER_FLAGS_AP;
#endif
  capa->max_scan_ssids = 1;

  return 0;
}

static int prv_drv_scan(void *priv, struct wpa_driver_scan_params *params) {
  static uint16_t freqs[PBL_WIFI_CHANS_MAX];
  struct prv_state *s = priv;
  struct pbl_wifi_scan_params scan = {
    // Without a name, not even the empty one, nothing is asked for
    .passive = params->num_ssids == 0U,
  };
  int ret;

  if (params->num_ssids > 0U && params->ssids[0].ssid_len > 0U) {
    scan.ssid = params->ssids[0].ssid;
    scan.ssid_len = params->ssids[0].ssid_len;
  }

  if (params->freqs != nullptr) {
    for (; params->freqs[scan.num_freqs] != 0 && scan.num_freqs < PBL_ARRAY_SIZE(freqs);
         scan.num_freqs++) {
      freqs[scan.num_freqs] = (uint16_t)params->freqs[scan.num_freqs];
    }
    scan.freqs_mhz = freqs;
  }

  prv_drop_results(s);

  ret = pbl_wifi_scan(s->wifi, &scan);
  if (ret != 0) {
    prv_scan_ended(s);
    return -1;
  }

  eloop_cancel_timeout(prv_scan_timeout, s, nullptr);
  eloop_register_timeout(SCAN_TIMEOUT_S, 0, prv_scan_timeout, s, nullptr);

  return 0;
}

static struct wpa_scan_results *prv_drv_get_scan_results(void *priv) {
  struct prv_state *s = priv;
  struct wpa_scan_results *results;

  results = os_zalloc(sizeof(*results));
  if (results == nullptr) {
    return nullptr;
  }

  pbl_mutex_lock(&s->lock, PBL_FOREVER);
  if (s->num_results > 0U) {
    results->res = os_calloc(s->num_results, sizeof(*results->res));
    if (results->res != nullptr) {
      os_memcpy(results->res, s->results, s->num_results * sizeof(*results->res));
      results->num = s->num_results;
      s->num_results = 0U;
    }
  }
  pbl_mutex_unlock(&s->lock);

  os_get_reltime(&results->fetch_time);

  return results;
}

static enum pbl_wifi_cipher prv_cipher(unsigned int suite) {
  switch (suite) {
    case WPA_CIPHER_CCMP:
      return PBL_WIFI_CIPHER_CCMP;
    case WPA_CIPHER_TKIP:
      return PBL_WIFI_CIPHER_TKIP;
    default:
      return PBL_WIFI_CIPHER_NONE;
  }
}

static int prv_drv_associate(void *priv, struct wpa_driver_associate_params *params) {
  struct prv_state *s = priv;
  const struct pbl_wifi_connect_params connect = {
    .ssid = params->ssid,
    .ssid_len = params->ssid_len,
    .bssid = params->bssid,
    .freq_mhz = (uint16_t)params->freq.freq,
    .auth = ((params->auth_alg & WPA_AUTH_ALG_SAE) != 0) ? PBL_WIFI_AUTH_SAE : PBL_WIFI_AUTH_OPEN,
    .pairwise = prv_cipher(params->pairwise_suite),
    .group = prv_cipher(params->group_suite),
    .mfp = params->mgmt_frame_protection == MGMT_FRAME_PROTECTION_REQUIRED,
    .ies = params->wpa_ie,
    .ies_len = params->wpa_ie_len,
  };

  if (params->ssid_len > sizeof(s->ssid)) {
    return -1;
  }

  os_memcpy(s->ssid, params->ssid, params->ssid_len);
  s->ssid_len = params->ssid_len;

  // An access point starts with its first beacon
  if (params->mode == IEEE80211_MODE_AP) {
    s->ap = true;
    s->freq_mhz = (uint16_t)params->freq.freq;
    return 0;
  }

  return (pbl_wifi_connect(s->wifi, &connect) == 0) ? 0 : -1;
}

static int prv_drv_deauthenticate(void *priv, const u8 *addr, u16 reason_code) {
  struct prv_state *s = priv;

  if (s->ap) {
    return 0;
  }

  // Given up on in the key handshake, as with a wrong passphrase
  if (s->wpa_s != nullptr && s->associated && prv_auth_failed(s->wpa_s)) {
    prv_failed(s, PBL_WPA_FAILURE_AUTH, reason_code);
  }

  s->associated = false;
  prv_set_link(s, false);

  return (pbl_wifi_disconnect(s->wifi, reason_code) == 0) ? 0 : -1;
}

static int prv_drv_set_key(void *priv, struct wpa_driver_set_key_params *params) {
  struct prv_state *s = priv;
  struct pbl_wifi_key key = {
    .idx = (uint8_t)params->key_idx,
    .pairwise = (params->key_flag & KEY_FLAG_PAIRWISE) != 0,
    .addr = s->ap ? params->addr : nullptr,
    .key = params->key,
    .key_len = params->key_len,
    .seq = (params->seq_len != 0U) ? params->seq : nullptr,
  };

  switch (params->alg) {
    case WPA_ALG_NONE:
      // The controller drops the keys of a connection with it
      return 0;
    case WPA_ALG_CCMP:
      key.cipher = PBL_WIFI_CIPHER_CCMP;
      break;
    case WPA_ALG_TKIP:
      key.cipher = PBL_WIFI_CIPHER_TKIP;
      break;
    case WPA_ALG_BIP_CMAC_128:
      key.cipher = PBL_WIFI_CIPHER_BIP_CMAC;
      break;
    default:
      return -1;
  }

  return (pbl_wifi_add_key(s->wifi, &key) == 0) ? 0 : -1;
}

static int prv_drv_set_supp_port(void *priv, int authorized) {
  struct prv_state *s = priv;

  return (pbl_wifi_set_port(s->wifi, authorized != 0) == 0) ? 0 : -1;
}

static int prv_drv_set_operstate(void *priv, int state) {
  struct prv_state *s = priv;

  prv_set_link(s, state != 0 && s->associated);

  return 0;
}

static int prv_drv_send_mlme(void *priv, const u8 *data, size_t data_len, int noack,
                             unsigned int freq, const u16 *csa_offs, size_t csa_offs_len,
                             int no_encrypt, unsigned int wait, int link_id) {
  struct prv_state *s = priv;

  return (pbl_wifi_send_mgmt(s->wifi, data, data_len) == 0) ? 0 : -1;
}

static int prv_drv_send_action(void *priv, unsigned int freq, unsigned int wait, const u8 *dst,
                               const u8 *src, const u8 *bssid, const u8 *data, size_t data_len,
                               int no_cck) {
  struct prv_state *s = priv;
  struct ieee80211_hdr *hdr;
  u8 *frame;
  int ret;

  // Only on the channel of the access point
  if (freq != 0U && freq != s->freq_mhz) {
    return -1;
  }

  frame = os_zalloc(IEEE80211_HDRLEN + data_len);
  if (frame == nullptr) {
    return -1;
  }
  hdr = (struct ieee80211_hdr *)frame;
  hdr->frame_control = IEEE80211_FC(WLAN_FC_TYPE_MGMT, WLAN_FC_STYPE_ACTION);
  os_memcpy(hdr->addr1, dst, ETH_ALEN);
  os_memcpy(hdr->addr2, src, ETH_ALEN);
  os_memcpy(hdr->addr3, bssid, ETH_ALEN);
  os_memcpy(&frame[IEEE80211_HDRLEN], data, data_len);

  ret = pbl_wifi_send_mgmt(s->wifi, frame, IEEE80211_HDRLEN + data_len);
  if (ret != 0) {
    os_free(frame);
    return -1;
  }

  prv_drop_sent(s);
  s->sent = frame;
  s->sent_len = IEEE80211_HDRLEN + data_len;
  eloop_register_timeout(0, 0, prv_action_sent, s, nullptr);

  return 0;
}

static int prv_drv_send_external_auth_status(void *priv, struct external_auth *params) {
  struct prv_state *s = priv;

  return (pbl_wifi_auth_done(s->wifi, params->status) == 0) ? 0 : -1;
}

static int prv_drv_signal_monitor(void *priv, int threshold, int hysteresis) {
  struct prv_state *s = priv;

  return (pbl_wifi_set_signal_threshold(s->wifi, (int8_t)threshold, (uint8_t)hysteresis) == 0) ? 0
                                                                                               : -1;
}

static int prv_drv_signal_poll(void *priv, struct wpa_signal_info *si) {
  struct prv_state *s = priv;
  struct pbl_wifi_link link;

  if (pbl_wifi_get_link(s->wifi, &link) != 0) {
    return -1;
  }

  os_memset(si, 0, sizeof(*si));
  si->frequency = s->freq_mhz;
  si->data.signal = link.rssi_dbm;
  si->data.current_tx_rate = link.tx_rate_kbps;
  si->current_noise = WPA_INVALID_NOISE;

  return 0;
}

#ifdef CONFIG_AP
static void prv_set_ap_up(struct prv_state *s, bool up) {
  if (s->ap_up == up) {
    return;
  }

  s->ap_up = up;
  if (s->cb != nullptr && s->cb->ap != nullptr) {
    s->cb->ap(up, s->arg);
  }
}

static int prv_add_mode(struct hostapd_hw_modes *mode, enum hostapd_hw_mode hw_mode,
                        const struct pbl_wifi_chan *chans, size_t num_chans, bool band_5g) {
  static const int rates_2g[] = {10, 20, 55, 110, 60, 90, 120, 180, 240, 360, 480, 540};
  const size_t first_rate = band_5g ? 4U : 0U;
  size_t n = 0U;

  mode->mode = hw_mode;
  mode->channels = os_calloc(num_chans, sizeof(*mode->channels));
  mode->rates = os_calloc(PBL_ARRAY_SIZE(rates_2g), sizeof(*mode->rates));
  if (mode->channels == nullptr || mode->rates == nullptr) {
    return -1;
  }

  for (size_t i = 0U; i < num_chans; i++) {
    struct hostapd_channel_data *chan = &mode->channels[n];
    u8 num;

    if ((chans[i].freq_mhz > BAND_5G_MHZ) != band_5g ||
        ieee80211_freq_to_chan(chans[i].freq_mhz, &num) == NUM_HOSTAPD_MODES) {
      continue;
    }
    chan->chan = (short)num;
    chan->freq = chans[i].freq_mhz;
    chan->max_tx_power = chans[i].power_dbm;
    chan->flag = chans[i].passive ? HOSTAPD_CHAN_NO_IR : 0;
    chan->allowed_bw = HOSTAPD_CHAN_WIDTH_20;
    n++;
  }
  mode->num_channels = (int)n;

  for (size_t i = first_rate; i < PBL_ARRAY_SIZE(rates_2g); i++) {
    mode->rates[mode->num_rates++] = rates_2g[i];
  }

  return 0;
}

// The channels of the country, with the rates every controller has
static struct hostapd_hw_modes *prv_drv_get_hw_feature_data(void *priv, u16 *num_modes, u16 *flags,
                                                            u8 *dfs) {
  struct prv_state *s = priv;
  struct pbl_wifi_chan chans[PBL_WIFI_CHANS_MAX];
  const size_t num_chans = pbl_wifi_get_channels(s->wifi, chans);
  struct hostapd_hw_modes *modes = os_calloc(2U, sizeof(*modes));

  *num_modes = 0U;
  *flags = 0U;
  *dfs = 0U;
  if (modes == nullptr) {
    return nullptr;
  }

  if (prv_add_mode(&modes[0], HOSTAPD_MODE_IEEE80211G, chans, num_chans, false) != 0 ||
      prv_add_mode(&modes[1], HOSTAPD_MODE_IEEE80211A, chans, num_chans, true) != 0) {
    hostapd_free_hw_features(modes, 2U);
    return nullptr;
  }
  *num_modes = 2U;

  return modes;
}

static enum pbl_wifi_cipher prv_ap_cipher(unsigned int ciphers) {
  if ((ciphers & WPA_CIPHER_CCMP) != 0U) {
    return PBL_WIFI_CIPHER_CCMP;
  }
  if ((ciphers & WPA_CIPHER_TKIP) != 0U) {
    return PBL_WIFI_CIPHER_TKIP;
  }

  return PBL_WIFI_CIPHER_NONE;
}

static int prv_drv_set_ap(void *priv, struct wpa_driver_ap_params *params) {
  struct prv_state *s = priv;
  const struct pbl_wifi_ap_params ap = {
    .ssid = params->ssid,
    .ssid_len = params->ssid_len,
    .hidden = params->hide_ssid != NO_SSID_HIDING,
    .freq_mhz = (params->freq != nullptr) ? (uint16_t)params->freq->freq : s->freq_mhz,
    .beacon_interval = (uint16_t)params->beacon_int,
    .dtim_period = (uint8_t)params->dtim_period,
    .head = params->head,
    .head_len = params->head_len,
    .tail = params->tail,
    .tail_len = params->tail_len,
    .pairwise = params->privacy ? prv_ap_cipher(params->pairwise_ciphers) : PBL_WIFI_CIPHER_NONE,
    .group = params->privacy ? prv_ap_cipher(params->group_cipher) : PBL_WIFI_CIPHER_NONE,
  };

  if (pbl_wifi_start_ap(s->wifi, &ap) != 0) {
    return -1;
  }

  s->freq_mhz = ap.freq_mhz;
  prv_set_ap_up(s, true);

  return 0;
}

static int prv_drv_stop_ap(void *priv, int link_id) {
  struct prv_state *s = priv;
  int ret = 0;

  if (s->ap_up) {
    ret = pbl_wifi_stop_ap(s->wifi);
  }
  prv_set_ap_up(s, false);

  return (ret == 0) ? 0 : -1;
}

static int prv_drv_deinit_ap(void *priv) {
  struct prv_state *s = priv;
  int ret = prv_drv_stop_ap(priv, -1);

  s->ap = false;

  return ret;
}

static int prv_drv_sta_add(void *priv, struct hostapd_sta_add_params *params) {
  struct prv_state *s = priv;
  u8 rates[WLAN_SUPP_RATES_MAX];
  const struct pbl_wifi_station_params sta = {
    .addr = params->addr,
    .aid = params->aid,
    .capability = params->capability,
    .listen_interval = params->listen_interval,
    .rates = rates,
    .num_rates = PBL_MIN(params->supp_rates_len, sizeof(rates)),
    .ht_caps = (const uint8_t *)params->ht_capabilities,
    .mfp = (params->flags & WPA_STA_MFP) != 0U,
  };

  // Its flags change through sta_set_flags
  if (params->set != 0) {
    return 0;
  }

  os_memcpy(rates, params->supp_rates, sta.num_rates);

  return (pbl_wifi_add_station(s->wifi, &sta) == 0) ? 0 : -1;
}

static void prv_station(struct prv_state *s, const u8 *addr, bool joined) {
  if (s->cb != nullptr && s->cb->station != nullptr) {
    s->cb->station(addr, joined, s->arg);
  }
}

static int prv_drv_sta_remove(void *priv, const u8 *addr) {
  struct prv_state *s = priv;
  int ret = pbl_wifi_remove_station(s->wifi, addr);

  if (ret == -ENOENT) {
    return 0;
  }

  return (ret == 0) ? 0 : -1;
}

static int prv_drv_sta_set_flags(void *priv, const u8 *addr, unsigned int total_flags,
                                 unsigned int flags_or, unsigned int flags_and) {
  struct prv_state *s = priv;
  const bool open = (total_flags & WPA_STA_AUTHORIZED) != 0U;

  // Only the port is the controller's
  if (((flags_or | ~flags_and) & WPA_STA_AUTHORIZED) == 0U) {
    return 0;
  }

  if (pbl_wifi_set_station_port(s->wifi, addr, open) != 0) {
    return -1;
  }
  prv_station(s, addr, open);

  return 0;
}

static int prv_send_leave(struct prv_state *s, u16 stype, const u8 *own_addr, const u8 *addr,
                          u16 reason) {
  struct ieee80211_mgmt mgmt = {0};

  mgmt.frame_control = IEEE80211_FC(WLAN_FC_TYPE_MGMT, stype);
  os_memcpy(mgmt.da, addr, ETH_ALEN);
  os_memcpy(mgmt.sa, own_addr, ETH_ALEN);
  os_memcpy(mgmt.bssid, own_addr, ETH_ALEN);
  // The reason sits at the same place in both frames
  mgmt.u.deauth.reason_code = host_to_le16(reason);

  return (pbl_wifi_send_mgmt(s->wifi, (const uint8_t *)&mgmt,
                             IEEE80211_HDRLEN + sizeof(mgmt.u.deauth)) == 0)
             ? 0
             : -1;
}

static int prv_drv_sta_deauth(void *priv, const u8 *own_addr, const u8 *addr, u16 reason,
                              int link_id) {
  return prv_send_leave(priv, WLAN_FC_STYPE_DEAUTH, own_addr, addr, reason);
}

static int prv_drv_sta_disassoc(void *priv, const u8 *own_addr, const u8 *addr, u16 reason) {
  return prv_send_leave(priv, WLAN_FC_STYPE_DISASSOC, own_addr, addr, reason);
}

static int prv_drv_hapd_send_eapol(void *priv, const u8 *addr, const u8 *data, size_t data_len,
                                   int encrypt, const u8 *own_addr, u32 flags, int link_id) {
  struct prv_state *s = priv;
  uint8_t hdr[ETH_HDR_LEN];
  const struct pbl_wifi_buf bufs[] = {{hdr, sizeof(hdr)}, {data, data_len}};

  os_memcpy(&hdr[0], addr, ETH_ALEN);
  os_memcpy(&hdr[ETH_ALEN], s->addr, ETH_ALEN);
  WPA_PUT_BE16(&hdr[2U * ETH_ALEN], PBL_WPA_ETHERTYPE);

  return (pbl_wifi_send(s->wifi, bufs, PBL_ARRAY_SIZE(bufs)) == 0) ? 0 : -1;
}
#endif

static const struct wpa_driver_ops s_driver = {
  .name = "pbl",
  .desc = "Wi-Fi controller class",
  .init = prv_drv_init,
  .deinit = prv_drv_deinit,
  .get_mac_addr = prv_drv_get_mac_addr,
  .get_bssid = prv_drv_get_bssid,
  .get_ssid = prv_drv_get_ssid,
  .get_capa = prv_drv_get_capa,
  .scan2 = prv_drv_scan,
  .get_scan_results2 = prv_drv_get_scan_results,
  .associate = prv_drv_associate,
  .deauthenticate = prv_drv_deauthenticate,
  .set_key = prv_drv_set_key,
  .set_supp_port = prv_drv_set_supp_port,
  .set_operstate = prv_drv_set_operstate,
  .send_mlme = prv_drv_send_mlme,
  .send_action = prv_drv_send_action,
  .send_external_auth_status = prv_drv_send_external_auth_status,
  .signal_monitor = prv_drv_signal_monitor,
  .signal_poll = prv_drv_signal_poll,
#ifdef CONFIG_AP
  .get_hw_feature_data = prv_drv_get_hw_feature_data,
  .set_ap = prv_drv_set_ap,
  .stop_ap = prv_drv_stop_ap,
  .deinit_ap = prv_drv_deinit_ap,
  .sta_add = prv_drv_sta_add,
  .sta_remove = prv_drv_sta_remove,
  .sta_set_flags = prv_drv_sta_set_flags,
  .sta_deauth = prv_drv_sta_deauth,
  .sta_disassoc = prv_drv_sta_disassoc,
  .hapd_send_eapol = prv_drv_hapd_send_eapol,
#endif
};

const struct wpa_driver_ops *const wpa_drivers[] = {&s_driver, nullptr};

int l2_packet_get_own_addr(struct l2_packet_data *l2, u8 *addr) {
  os_memcpy(addr, s_state.addr, ETH_ALEN);

  return 0;
}

int l2_packet_send(struct l2_packet_data *l2, const u8 *dst_addr, u16 proto, const u8 *buf,
                   size_t len) {
  struct prv_state *s = &s_state;
  uint8_t hdr[ETH_HDR_LEN];
  struct pbl_wifi_buf bufs[2];
  size_t num = 0U;

  if (l2 == nullptr) {
    return -1;
  }

  if (l2->l2_hdr == 0) {
    os_memcpy(&hdr[0], dst_addr, ETH_ALEN);
    os_memcpy(&hdr[ETH_ALEN], s->addr, ETH_ALEN);
    WPA_PUT_BE16(&hdr[2U * ETH_ALEN], proto);
    bufs[num++] = (struct pbl_wifi_buf){hdr, sizeof(hdr)};
  }
  bufs[num++] = (struct pbl_wifi_buf){buf, len};

  return (pbl_wifi_send(s->wifi, bufs, num) == 0) ? 0 : -1;
}

struct l2_packet_data *l2_packet_init(const char *ifname, const u8 *own_addr,
                                      unsigned short protocol,
                                      void (*rx_callback)(void *ctx, const u8 *src_addr,
                                                          const u8 *buf, size_t len),
                                      void *rx_callback_ctx, int l2_hdr) {
  struct prv_state *s = &s_state;
  struct l2_packet_data *l2;

  l2 = os_zalloc(sizeof(*l2));
  if (l2 == nullptr) {
    return nullptr;
  }

  l2->rx_callback = rx_callback;
  l2->rx_callback_ctx = rx_callback_ctx;
  l2->protocol = protocol;
  l2->l2_hdr = l2_hdr;

  if (protocol == PBL_WPA_ETHERTYPE) {
    s->l2 = l2;
  }

  return l2;
}

struct l2_packet_data *l2_packet_init_bridge(const char *br_ifname, const char *ifname,
                                             const u8 *own_addr, unsigned short protocol,
                                             void (*rx_callback)(void *ctx, const u8 *src_addr,
                                                                 const u8 *buf, size_t len),
                                             void *rx_callback_ctx, int l2_hdr) {
  return l2_packet_init(br_ifname, own_addr, protocol, rx_callback, rx_callback_ctx, l2_hdr);
}

void l2_packet_deinit(struct l2_packet_data *l2) {
  if (l2 == nullptr) {
    return;
  }

  if (s_state.l2 == l2) {
    s_state.l2 = nullptr;
  }
  os_free(l2);
}

int l2_packet_get_ip_addr(struct l2_packet_data *l2, char *buf, size_t len) {
  return -1;
}

void l2_packet_notify_auth_start(struct l2_packet_data *l2) {
}

int l2_packet_set_packet_filter(struct l2_packet_data *l2, enum l2_packet_filter_type type) {
  return -1;
}

static void prv_run_call(void *ctx) {
  struct prv_call *call = ctx;

  call->ret = call->fn(call);
  pbl_sem_give(&call->done);
}

static int prv_call(struct prv_call *call) {
  int ret;

  pbl_sem_init(&call->done, 0U, 1U);

  ret = eloop_pbl_post(prv_run_call, call);
  if (ret != 0) {
    return ret;
  }

  (void)pbl_sem_take(&call->done, PBL_FOREVER);

  return call->ret;
}

static int prv_do_set_signal_threshold(struct prv_call *call) {
  struct prv_state *s = &s_state;
  char bgscan[sizeof(BGSCAN_FMT) + 4U];

  if (s->wpa_s == nullptr) {
    return -ENETDOWN;
  }

  (void)os_snprintf(bgscan, sizeof(bgscan), BGSCAN_FMT, call->signal_dbm);
  os_free(s->wpa_s->conf->bgscan);
  s->wpa_s->conf->bgscan = os_strdup(bgscan);
  if (s->wpa_s->conf->bgscan == nullptr) {
    return -ENOMEM;
  }
  wpa_supplicant_reset_bgscan(s->wpa_s);

  return 0;
}

static int prv_do_start(struct prv_call *call) {
  struct prv_state *s = &s_state;
  struct wpa_interface iface = {
    .ifname = IFNAME,
    .driver = "pbl",
  };

  if (s->wpa_s != nullptr) {
    return -EALREADY;
  }

  s->wpa_s = wpa_supplicant_add_iface(s->global, &iface, nullptr);
  if (s->wpa_s == nullptr) {
    return -EIO;
  }

  // WPA3 on the one group the crypto offers, by either way of finding the password element
  if (s->wpa_s->conf->sae_groups == nullptr) {
    s->wpa_s->conf->sae_groups = os_calloc(2U, sizeof(int));
    if (s->wpa_s->conf->sae_groups != nullptr) {
      s->wpa_s->conf->sae_groups[0] = SAE_GROUP;
    }
  }
  s->wpa_s->conf->sae_pwe = SAE_PWE_BOTH;
  s->wanted = false;

  return prv_do_set_signal_threshold(call);
}

static int prv_do_stop(struct prv_call *call) {
  struct prv_state *s = &s_state;

  if (s->wpa_s == nullptr) {
    return -EALREADY;
  }

  (void)wpa_supplicant_remove_iface(s->global, s->wpa_s, 0);
  s->wpa_s = nullptr;
  prv_set_link(s, false);

  return 0;
}

// Back to a station
static void prv_leave_ap(struct prv_state *s) {
#ifdef CONFIG_AP
  if (s->wpa_s->ap_iface != nullptr) {
    wpa_supplicant_ap_deinit(s->wpa_s);
    (void)wpa_supplicant_remove_all_networks(s->wpa_s);
  }
#endif
}

static int prv_do_disconnect(struct prv_call *call) {
  struct prv_state *s = &s_state;

  if (s->wpa_s == nullptr) {
    return -ENETDOWN;
  }

  if (s->ap) {
    return -EBUSY;
  }

  s->wanted = false;
  wpas_request_disconnection(s->wpa_s);
  (void)wpa_supplicant_remove_all_networks(s->wpa_s);

  return 0;
}

static int prv_set(struct wpa_ssid *ssid, const char *key, const char *fmt, ...) {
  char value[CONFIG_STR_MAX];
  va_list ap;

  va_start(ap, fmt);
  (void)vsnprintf(value, sizeof(value), fmt, ap);
  va_end(ap);

  return (wpa_config_set(ssid, key, value, 0) == 0) ? 0 : -EINVAL;
}

// A passphrase as a quoted string, or as given to SAE alone, without the length WPA2 asks for
static int prv_set_passphrase(struct wpa_ssid *ssid, const char *key, const char *passphrase) {
  const size_t len = os_strlen(passphrase) + 3U;
  char *value = os_malloc(len);
  int ret;

  if (value == nullptr) {
    return -ENOMEM;
  }

  (void)os_snprintf(value, len, "\"%s\"", passphrase);
  ret = (wpa_config_set(ssid, key, value, 0) == 0) ? 0 : -EINVAL;
  bin_clear_free(value, len);

  return ret;
}

static int prv_set_auth(struct wpa_ssid *ssid, const struct pbl_wpa_network *net) {
  const size_t len = (net->passphrase != nullptr) ? os_strlen(net->passphrase) : 0U;
  const bool psk_ok = len >= PASSPHRASE_MIN && len <= PASSPHRASE_MAX;
  const char *key_mgmt;
  int pmf = MGMT_FRAME_PROTECTION_OPTIONAL;
  int ret;

  if (net->passphrase == nullptr) {
    switch (net->auth) {
      case PBL_WPA_AUTH_AUTO:
        // Enhanced Open where the access point offers it, else none
        key_mgmt = "OWE";
        break;
      case PBL_WPA_AUTH_OWE:
        key_mgmt = "OWE";
        pmf = MGMT_FRAME_PROTECTION_REQUIRED;
        ret = prv_set(ssid, "owe_only", "1");
        if (ret != 0) {
          return ret;
        }
        break;
      default:
        return -EINVAL;
    }
    return prv_set(ssid, "key_mgmt", "%s", key_mgmt) || prv_set(ssid, "ieee80211w", "%d", pmf);
  }

  switch (net->auth) {
    case PBL_WPA_AUTH_AUTO:
      key_mgmt = psk_ok ? "WPA-PSK WPA-PSK-SHA256 SAE" : "SAE";
      break;
    case PBL_WPA_AUTH_WPA2:
      if (!psk_ok) {
        return -EINVAL;
      }
      key_mgmt = "WPA-PSK WPA-PSK-SHA256";
      break;
    case PBL_WPA_AUTH_WPA3:
      key_mgmt = "SAE";
      pmf = MGMT_FRAME_PROTECTION_REQUIRED;
      break;
    default:
      return -EINVAL;
  }

  if (len == 0U || prv_set(ssid, "key_mgmt", "%s", key_mgmt) != 0 ||
      prv_set(ssid, "ieee80211w", "%d", pmf) != 0) {
    return -EINVAL;
  }

  if (psk_ok) {
    ret = prv_set_passphrase(ssid, "psk", net->passphrase);
    if (ret != 0) {
      return ret;
    }
    wpa_config_update_psk(ssid);
  }

  return prv_set_passphrase(ssid, "sae_password", net->passphrase);
}

static int prv_add_network(struct wpa_supplicant *wpa_s, const struct pbl_wpa_network *net,
                           int priority) {
  char hex[2U * SSID_MAX_LEN + 1U];
  struct wpa_ssid *ssid;
  int ret;

  ssid = wpa_supplicant_add_network(wpa_s);
  if (ssid == nullptr) {
    return -ENOMEM;
  }

  (void)wpa_snprintf_hex(hex, sizeof(hex), net->ssid, net->ssid_len);
  ret = prv_set(ssid, "ssid", "%s", hex);
  if (ret == 0) {
    ret = prv_set(ssid, "priority", "%d", priority);
  }
  if (ret == 0 && net->hidden) {
    ret = prv_set(ssid, "scan_ssid", "1");
  }
  if (ret == 0 && net->bssid != nullptr) {
    ret = prv_set(ssid, "bssid", MACSTR, MAC2STR(net->bssid));
  }
  if (ret == 0 && net->num_freqs > 0U) {
    char freqs[CONFIG_STR_MAX];
    size_t pos = 0U;

    for (size_t i = 0U; i < net->num_freqs && pos + 6U < sizeof(freqs); i++) {
      pos += (size_t)os_snprintf(&freqs[pos], sizeof(freqs) - pos, "%s%u", (i > 0U) ? " " : "",
                                 net->freqs_mhz[i]);
    }
    ret = prv_set(ssid, "freq_list", "%s", freqs) || prv_set(ssid, "scan_freq", "%s", freqs);
  }
  if (ret == 0) {
    ret = prv_set_auth(ssid, net);
  }

  return (ret == 0 || ret == -ENOMEM) ? ret : -EINVAL;
}

static int prv_do_set_networks(struct prv_call *call) {
  struct prv_state *s = &s_state;
  int ret = 0;

  if (s->wpa_s == nullptr) {
    return -ENETDOWN;
  }

  prv_leave_ap(s);
  s->wanted = false;
  (void)wpa_supplicant_remove_all_networks(s->wpa_s);

  // The first one first, where several are found
  for (size_t i = 0U; ret == 0 && i < call->num_networks; i++) {
    ret = prv_add_network(s->wpa_s, &call->networks[i], (int)(call->num_networks - i));
  }
  if (ret != 0) {
    (void)wpa_supplicant_remove_all_networks(s->wpa_s);
    return ret;
  }

  if (call->num_networks > 0U) {
    s->wanted = true;
    wpa_supplicant_select_network(s->wpa_s, nullptr);
  }

  return 0;
}

static int prv_do_scan(struct prv_call *call) {
  const struct pbl_wpa_scan *scan = call->scan;
  struct prv_state *s = &s_state;
  struct wpa_supplicant *wpa_s = s->wpa_s;

  if (wpa_s == nullptr) {
    return -ENETDOWN;
  }

  os_free(wpa_s->manual_scan_freqs);
  wpa_s->manual_scan_freqs = nullptr;
  if (scan->num_freqs > 0U) {
    wpa_s->manual_scan_freqs = os_calloc(scan->num_freqs + 1U, sizeof(int));
    if (wpa_s->manual_scan_freqs == nullptr) {
      return -ENOMEM;
    }
    for (size_t i = 0U; i < scan->num_freqs; i++) {
      wpa_s->manual_scan_freqs[i] = scan->freqs_mhz[i];
    }
  }

  os_free(wpa_s->ssids_from_scan_req);
  wpa_s->ssids_from_scan_req = nullptr;
  wpa_s->num_ssids_from_scan_req = 0U;
  if (scan->ssid != nullptr) {
    wpa_s->ssids_from_scan_req = os_zalloc(sizeof(*wpa_s->ssids_from_scan_req));
    if (wpa_s->ssids_from_scan_req == nullptr) {
      return -ENOMEM;
    }
    os_memcpy(wpa_s->ssids_from_scan_req[0].ssid, scan->ssid, scan->ssid_len);
    wpa_s->ssids_from_scan_req[0].ssid_len = scan->ssid_len;
    wpa_s->num_ssids_from_scan_req = 1U;
  }

  wpa_s->manual_scan_passive = scan->passive;
  wpa_s->scan_req = MANUAL_SCAN_REQ;
  wpa_supplicant_req_scan(wpa_s, 0, 0);

  return 0;
}

#ifdef CONFIG_AP
static int prv_set_ap_auth(struct wpa_ssid *ssid, const struct pbl_wpa_ap *ap) {
  size_t len;
  bool psk_ok;
  const char *key_mgmt;
  int pmf = MGMT_FRAME_PROTECTION_OPTIONAL;
  int ret;

  // The access point of the supplicant has no Enhanced Open
  if (ap->passphrase == nullptr) {
    return (ap->auth == PBL_WPA_AUTH_AUTO) ? prv_set(ssid, "key_mgmt", "NONE") : -EINVAL;
  }

  len = os_strlen(ap->passphrase);
  psk_ok = len >= PASSPHRASE_MIN && len <= PASSPHRASE_MAX;
  switch (ap->auth) {
    case PBL_WPA_AUTH_AUTO:
      key_mgmt = "WPA-PSK SAE";
      break;
    case PBL_WPA_AUTH_WPA2:
      key_mgmt = "WPA-PSK";
      break;
    case PBL_WPA_AUTH_WPA3:
      key_mgmt = "SAE";
      pmf = MGMT_FRAME_PROTECTION_REQUIRED;
      break;
    default:
      return -EINVAL;
  }
  // A WPA2 station needs the length it asks for
  if (len == 0U || (!psk_ok && ap->auth != PBL_WPA_AUTH_WPA3)) {
    return -EINVAL;
  }

  if (prv_set(ssid, "key_mgmt", "%s", key_mgmt) != 0 ||
      prv_set(ssid, "ieee80211w", "%d", pmf) != 0 || prv_set(ssid, "proto", "RSN") != 0) {
    return -EINVAL;
  }

  if (psk_ok) {
    ret = prv_set_passphrase(ssid, "psk", ap->passphrase);
    if (ret != 0) {
      return ret;
    }
    wpa_config_update_psk(ssid);
  }

  return prv_set_passphrase(ssid, "sae_password", ap->passphrase);
}

static int prv_do_start_ap(struct prv_call *call) {
  const struct pbl_wpa_ap *ap = call->ap;
  struct prv_state *s = &s_state;
  char hex[2U * SSID_MAX_LEN + 1U];
  struct wpa_ssid *ssid;
  int ret;

  if (s->wpa_s == nullptr) {
    return -ENETDOWN;
  }
  if (s->wpa_s->ap_iface != nullptr) {
    return -EALREADY;
  }

  s->wanted = false;
  wpas_request_disconnection(s->wpa_s);
  (void)wpa_supplicant_remove_all_networks(s->wpa_s);

  ssid = wpa_supplicant_add_network(s->wpa_s);
  if (ssid == nullptr) {
    return -ENOMEM;
  }

  (void)wpa_snprintf_hex(hex, sizeof(hex), ap->ssid, ap->ssid_len);
  ret = prv_set(ssid, "ssid", "%s", hex);
  if (ret == 0) {
    ret = prv_set(ssid, "mode", "%d", WPAS_MODE_AP);
  }
  if (ret == 0) {
    ret = prv_set(ssid, "frequency", "%u", ap->freq_mhz);
  }
  if (ret == 0 && ap->hidden) {
    ret = prv_set(ssid, "ignore_broadcast_ssid", "1");
  }
  if (ret == 0) {
    ret = prv_set(ssid, "beacon_int", "%d", AP_BEACON_INT);
  }
  // None of the scans of a station
  if (ret == 0) {
    ret = prv_set(ssid, "bgscan", "\"\"");
  }
  if (ret == 0) {
    ret = prv_set(ssid, "dtim_period", "%d", AP_DTIM);
  }
  if (ret == 0) {
    ret = prv_set_ap_auth(ssid, ap);
  }
  if (ret != 0) {
    (void)wpa_supplicant_remove_all_networks(s->wpa_s);
    return (ret == -ENOMEM) ? ret : -EINVAL;
  }

  ssid->disabled = 0;
  s->wpa_s->conf->max_num_sta = (int)ap->max_stations;
  wpa_supplicant_associate(s->wpa_s, nullptr, ssid);
  if (s->wpa_s->ap_iface == nullptr || !s->ap_up) {
    wpa_supplicant_ap_deinit(s->wpa_s);
    (void)wpa_supplicant_remove_all_networks(s->wpa_s);
    s->ap = false;
    return -EIO;
  }

  return 0;
}

static int prv_do_stop_ap(struct prv_call *call) {
  struct prv_state *s = &s_state;

  if (s->wpa_s == nullptr) {
    return -ENETDOWN;
  }
  if (s->wpa_s->ap_iface == nullptr) {
    return -EALREADY;
  }

  prv_leave_ap(s);

  return 0;
}
#endif

static void prv_thread(void *arg) {
  struct prv_state *s = arg;
  struct wpa_params params = {
    .wpa_debug_level = MSG_INFO,
  };

  (void)eloop_init();
  s->global = wpa_supplicant_init(&params);

  for (;;) {
    eloop_run();
  }
}

int pbl_wpa_start(const struct pbl_wifi *wifi, int8_t signal_dbm,
                  const struct pbl_wpa_callbacks *cb, void *arg) {
  struct prv_state *s = &s_state;
  struct prv_call call = {
    .fn = prv_do_start,
    .signal_dbm = signal_dbm,
  };

  if (!s->thread_started) {
    const struct pbl_thread_attr attr = {
      .name = "wpa",
      .entry = prv_thread,
      .arg = s,
      .prio = CONFIG_WPA_SUPPLICANT_THREAD_PRIO,
      .privileged = true,
      .stack = s_stack,
      .stack_size = sizeof(s_stack),
    };
    int ret = pbl_thread_create(&s_thread, &attr);

    if (ret != 0) {
      return ret;
    }
    s->thread_started = true;
  }

  s->wifi = wifi;
  s->cb = cb;
  s->arg = arg;

  return prv_call(&call);
}

int pbl_wpa_stop(void) {
  struct prv_call call = {.fn = prv_do_stop};

  return prv_call(&call);
}

int pbl_wpa_set_networks(const struct pbl_wpa_network *networks, size_t num) {
  struct prv_call call = {
    .fn = prv_do_set_networks,
    .networks = networks,
    .num_networks = num,
  };

  for (size_t i = 0U; i < num; i++) {
    if (networks[i].ssid_len == 0U || networks[i].ssid_len > SSID_MAX_LEN ||
        networks[i].num_freqs > PBL_WIFI_CHANS_MAX) {
      return -EINVAL;
    }
  }

  return prv_call(&call);
}

int pbl_wpa_set_signal_threshold(int8_t dbm) {
  struct prv_call call = {
    .fn = prv_do_set_signal_threshold,
    .signal_dbm = dbm,
  };

  return prv_call(&call);
}

int pbl_wpa_disconnect(void) {
  struct prv_call call = {.fn = prv_do_disconnect};

  return prv_call(&call);
}

int pbl_wpa_scan(const struct pbl_wpa_scan *scan) {
  struct prv_call call = {
    .fn = prv_do_scan,
    .scan = scan,
  };

  if (scan->ssid_len > SSID_MAX_LEN || scan->num_freqs > PBL_WIFI_CHANS_MAX) {
    return -EINVAL;
  }

  return prv_call(&call);
}

int pbl_wpa_start_ap(const struct pbl_wpa_ap *ap) {
#ifdef CONFIG_AP
  struct prv_call call = {
    .fn = prv_do_start_ap,
    .ap = ap,
  };

  if (ap->ssid_len == 0U || ap->ssid_len > SSID_MAX_LEN) {
    return -EINVAL;
  }

  return prv_call(&call);
#else
  return -ENOSYS;
#endif
}

int pbl_wpa_stop_ap(void) {
#ifdef CONFIG_AP
  struct prv_call call = {.fn = prv_do_stop_ap};

  return prv_call(&call);
#else
  return -EALREADY;
#endif
}
