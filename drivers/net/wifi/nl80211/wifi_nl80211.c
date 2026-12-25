/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "wifi_nl80211_bottom.h"

#include <errno.h>
#include <string.h>

#include <pbl/drivers/net/wifi/nl80211.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/thread.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

#include <pbl_arch_posix.h>

PBL_LOG_MODULE_DEFINE(driver_wifi_nl80211, CONFIG_DRIVER_WIFI_LOG_LEVEL);

#define HDR_LEN         24U
#define HDR_BSSID       16U
#define FC_SUBTYPE_MASK 0x00fcU
#define FC_AUTH         0x00b0U
#define AUTH_SEQ        2U
#define AUTH_STATUS     4U
#define AUTH_FIXED      6U
#define ASSOC_STATUS    2U
#define ASSOC_FIXED     6U
#define DEAUTH_FIXED    2U
#define BEACON_FIXED    12U
#define STATUS_FAILURE  1U
#define REASON_LEAVING  3U
#define IES_MAX         512U
#define SIGNAL_HYST_DB  2U
#define SUITE_TKIP      0x000fac02U
#define SUITE_CCMP      0x000fac04U
#define SUITE_BIP_CMAC  0x000fac06U

static_assert(WIFI_NL_ADDR_LEN == PBL_WIFI_ADDR_LEN);

enum prv_link {
  LINK_IDLE,
  LINK_AUTH,
  LINK_ASSOC,
  LINK_UP,
};

struct prv_state {
  struct pbl_thread thread;
  struct pbl_sem event;
  bool thread_started;
  bool has_addr;
  uint8_t addr[PBL_WIFI_ADDR_LEN];
  enum prv_link link;
  bool ap;
  bool sae;
  bool auth_required;
  uint8_t bssid[PBL_WIFI_ADDR_LEN];
  uint8_t prev_bssid[PBL_WIFI_ADDR_LEN];
  bool has_prev;
  uint16_t freq;
  uint8_t ssid[PBL_WIFI_SSID_MAX];
  size_t ssid_len;
  uint8_t ies[IES_MAX];
  size_t ies_len;
  uint32_t pairwise;
  uint32_t group;
  bool mfp;
  uint8_t frame[PBL_WIFI_FRAME_MAX];
  struct wifi_nl_event ev;
};

static struct prv_state s_state = {
  .event = PBL_SEM_INITIALIZER(0, 1),
};

PBL_THREAD_STACK_DEFINE(s_stack, 4096);

static const uint32_t s_suites[] = {
  [PBL_WIFI_CIPHER_NONE] = 0U,
  [PBL_WIFI_CIPHER_TKIP] = SUITE_TKIP,
  [PBL_WIFI_CIPHER_CCMP] = SUITE_CCMP,
  [PBL_WIFI_CIPHER_BIP_CMAC] = SUITE_BIP_CMAC,
};

static void prv_event_isr(void *arg) {
  pbl_sem_give(&s_state.event);
}

void wifi_nl_event_ready(void) {
  pbl_posix_irq_run(prv_event_isr, NULL);
}

static void prv_rx_isr(void *arg) {
  pbl_wifi_report_rx(NL80211_WIFI);
}

void wifi_nl_rx_ready(void) {
  pbl_posix_irq_run(prv_rx_isr, NULL);
}

static void prv_fail(uint16_t status) {
  struct pbl_wifi_connect_result result = {.status = status};
  struct prv_state *s = &s_state;

  if (s->link != LINK_IDLE) {
    (void)wifi_nl_bottom_deauth(s->bssid, REASON_LEAVING);
  }
  s->link = LINK_IDLE;
  memcpy(result.bssid, s->bssid, sizeof(result.bssid));
  pbl_wifi_report_connected(NL80211_WIFI, &result);
}

static void prv_assoc(void) {
  struct prv_state *s = &s_state;
  int ret;

  s->link = LINK_ASSOC;
  ret = wifi_nl_bottom_assoc(s->bssid, s->has_prev ? s->prev_bssid : nullptr, s->freq, s->ssid,
                             s->ssid_len, s->ies, s->ies_len, s->pairwise, s->group, s->mfp);
  if (ret != 0) {
    PBL_LOG_DBG("association failed: %d", ret);
    prv_fail(STATUS_FAILURE);
  }
}

static void prv_on_bss(const struct wifi_nl_event *ev) {
  struct pbl_wifi_bss bss = {
    .freq_mhz = ev->freq,
    .rssi_dbm = ev->signal,
    .capability = ev->capability,
    .ies = ev->data,
    .ies_len = ev->len,
  };

  memcpy(bss.bssid, ev->addr, sizeof(bss.bssid));
  pbl_wifi_report_scan_result(NL80211_WIFI, &bss);
}

static void prv_on_auth(const struct wifi_nl_event *ev) {
  struct prv_state *s = &s_state;
  uint16_t status;

  if (s->link != LINK_AUTH || ev->len < HDR_LEN + AUTH_FIXED) {
    return;
  }

  if (s->sae) {
    pbl_wifi_report_mgmt(NL80211_WIFI, ev->data, ev->len);
    return;
  }

  status = pbl_get_le16(&ev->data[HDR_LEN + AUTH_STATUS]);
  if (status != 0U) {
    prv_fail(status);
    return;
  }

  prv_assoc();
}

static void prv_on_assoc(const struct wifi_nl_event *ev) {
  struct prv_state *s = &s_state;
  struct pbl_wifi_connect_result result = {0};

  if (s->link != LINK_ASSOC || ev->len < HDR_LEN + ASSOC_FIXED) {
    return;
  }

  result.status = pbl_get_le16(&ev->data[HDR_LEN + ASSOC_STATUS]);
  if (result.status != 0U) {
    prv_fail(result.status);
    return;
  }

  s->link = LINK_UP;
  memcpy(result.bssid, s->bssid, sizeof(result.bssid));
  result.freq_mhz = s->freq;
  result.req_ies = s->ies;
  result.req_ies_len = s->ies_len;
  result.resp_ies = &ev->data[HDR_LEN + ASSOC_FIXED];
  result.resp_ies_len = ev->len - HDR_LEN - ASSOC_FIXED;
  pbl_wifi_report_connected(NL80211_WIFI, &result);
}

static void prv_on_deauth(const struct wifi_nl_event *ev) {
  struct prv_state *s = &s_state;
  uint16_t reason = REASON_LEAVING;

  // Leaving the access point moved from
  if (ev->len < HDR_LEN + DEAUTH_FIXED ||
      memcmp(&ev->data[HDR_BSSID], s->bssid, PBL_WIFI_ADDR_LEN) != 0) {
    return;
  }
  reason = pbl_get_le16(&ev->data[HDR_LEN]);

  switch (s->link) {
    case LINK_UP:
      s->link = LINK_IDLE;
      pbl_wifi_report_disconnected(NL80211_WIFI, reason);
      break;
    case LINK_AUTH:
    case LINK_ASSOC:
      s->link = LINK_IDLE;
      prv_fail(STATUS_FAILURE);
      break;
    default:
      break;
  }
}

static void prv_handle(const struct wifi_nl_event *ev) {
  struct prv_state *s = &s_state;

  switch (ev->type) {
    case WIFI_NL_EV_BSS:
      prv_on_bss(ev);
      break;
    case WIFI_NL_EV_SCAN_DONE:
      pbl_wifi_report_scan_done(NL80211_WIFI, ev->status);
      break;
    case WIFI_NL_EV_AUTH:
      prv_on_auth(ev);
      break;
    case WIFI_NL_EV_ASSOC:
      prv_on_assoc(ev);
      break;
    case WIFI_NL_EV_TIMEOUT:
      if (s->link == LINK_AUTH || s->link == LINK_ASSOC) {
        prv_fail(STATUS_FAILURE);
      }
      break;
    case WIFI_NL_EV_DEAUTH:
      prv_on_deauth(ev);
      break;
    case WIFI_NL_EV_FRAME:
      pbl_wifi_report_mgmt(NL80211_WIFI, ev->data, ev->len);
      break;
    case WIFI_NL_EV_SIGNAL:
      if (s->link == LINK_UP) {
        pbl_wifi_report_signal(NL80211_WIFI, ev->status != 0, ev->signal);
      }
      break;
    case WIFI_NL_EV_TX_STATUS:
      pbl_wifi_report_mgmt_sent(NL80211_WIFI, ev->data, ev->len, ev->status != 0);
      break;
  }
}

static void prv_thread(void *arg) {
  struct prv_state *s = &s_state;

  for (;;) {
    (void)pbl_sem_take(&s->event, PBL_FOREVER);
    if (s->auth_required) {
      s->auth_required = false;
      if (s->link == LINK_AUTH) {
        pbl_wifi_report_auth_required(NL80211_WIFI, s->bssid);
      }
    }
    while (wifi_nl_bottom_next_event(&s->ev) == 0) {
      prv_handle(&s->ev);
    }
  }
}

static int prv_start(const struct pbl_wifi *wifi) {
  struct prv_state *s = &s_state;

  if (!s->thread_started) {
    struct pbl_thread_attr attr = {
      .name = "wifi_nl80211",
      .entry = prv_thread,
      .prio = CONFIG_WIFI_NL80211_THREAD_PRIO,
      .privileged = true,
      .stack = s_stack,
      .stack_size = sizeof(s_stack),
    };

    (void)pbl_thread_create(&s->thread, &attr);
    s->thread_started = true;
  }

  s->link = LINK_IDLE;
  s->ap = false;

  return wifi_nl_bottom_start(s->has_addr ? s->addr : nullptr, s->addr);
}

static int prv_stop(const struct pbl_wifi *wifi) {
  s_state.link = LINK_IDLE;
  s_state.ap = false;
  wifi_nl_bottom_stop();

  return 0;
}

static int prv_get_addr(const struct pbl_wifi *wifi, uint8_t addr[PBL_WIFI_ADDR_LEN]) {
  memcpy(addr, s_state.addr, PBL_WIFI_ADDR_LEN);

  return 0;
}

static int prv_set_addr(const struct pbl_wifi *wifi, const uint8_t *addr) {
  struct prv_state *s = &s_state;

  s->has_addr = addr != nullptr;
  if (addr != nullptr) {
    memcpy(s->addr, addr, PBL_WIFI_ADDR_LEN);
  }

  return 0;
}

// The channels are taken again at each scan
static int prv_update_channels(const struct pbl_wifi *wifi) {
  return 0;
}

static int prv_scan(const struct pbl_wifi *wifi, const struct pbl_wifi_scan_params *params) {
  struct pbl_wifi_chan chans[PBL_WIFI_CHANS_MAX];
  uint16_t freqs[PBL_WIFI_CHANS_MAX];
  size_t num = params->num_freqs;
  const uint16_t *list = params->freqs_mhz;

  if (num == 0U) {
    num = pbl_wifi_get_channels(wifi, chans);
    for (size_t i = 0U; i < num; i++) {
      freqs[i] = chans[i].freq_mhz;
    }
    list = freqs;
  }

  return wifi_nl_bottom_scan(params->ssid, params->ssid_len, list, num, params->passive);
}

static int prv_connect(const struct pbl_wifi *wifi, const struct pbl_wifi_connect_params *params) {
  struct prv_state *s = &s_state;
  int ret;

  if (params->bssid == nullptr || params->freq_mhz == 0U || params->ssid_len > PBL_WIFI_SSID_MAX ||
      params->ies_len > IES_MAX || params->pairwise >= PBL_ARRAY_SIZE(s_suites) ||
      params->group >= PBL_ARRAY_SIZE(s_suites)) {
    return -EINVAL;
  }
  if (s->ap || (s->link != LINK_IDLE && s->link != LINK_UP)) {
    return -EBUSY;
  }

  // Moving to another access point of the network reassociates
  s->has_prev = s->link == LINK_UP;
  memcpy(s->prev_bssid, s->bssid, PBL_WIFI_ADDR_LEN);
  memcpy(s->bssid, params->bssid, PBL_WIFI_ADDR_LEN);
  s->freq = params->freq_mhz;
  memcpy(s->ssid, params->ssid, params->ssid_len);
  s->ssid_len = params->ssid_len;
  memcpy(s->ies, params->ies, params->ies_len);
  s->ies_len = params->ies_len;
  s->pairwise = s_suites[params->pairwise];
  s->group = s_suites[params->group];
  s->mfp = params->mfp;
  s->sae = params->auth == PBL_WIFI_AUTH_SAE;
  s->link = LINK_AUTH;

  // Told from the thread, not from within this call
  if (s->sae) {
    s->auth_required = true;
    pbl_sem_give(&s->event);
    return 0;
  }

  ret = wifi_nl_bottom_auth(s->bssid, s->freq, s->ssid, s->ssid_len, false, nullptr, 0U);
  if (ret != 0) {
    s->link = LINK_IDLE;
  }

  return ret;
}

static int prv_disconnect(const struct pbl_wifi *wifi, uint16_t reason) {
  return wifi_nl_bottom_deauth(s_state.bssid, reason);
}

static int prv_send_mgmt(const struct pbl_wifi *wifi, const uint8_t *frame, size_t len) {
  struct prv_state *s = &s_state;

  if (len < HDR_LEN) {
    return -EINVAL;
  }

  if (!s->ap && (pbl_get_le16(frame) & FC_SUBTYPE_MASK) == FC_AUTH) {
    if (len < HDR_LEN + AUTH_SEQ || s->link != LINK_AUTH) {
      return -EINVAL;
    }
    return wifi_nl_bottom_auth(s->bssid, s->freq, s->ssid, s->ssid_len, true,
                               &frame[HDR_LEN + AUTH_SEQ], len - HDR_LEN - AUTH_SEQ);
  }

  return wifi_nl_bottom_frame(frame, len);
}

static int prv_auth_done(const struct pbl_wifi *wifi, uint16_t status) {
  struct prv_state *s = &s_state;

  if (s->link != LINK_AUTH) {
    return -EINVAL;
  }

  if (status != 0U) {
    prv_fail(status);
    return 0;
  }

  prv_assoc();
  return 0;
}

static int prv_add_key(const struct pbl_wifi *wifi, const struct pbl_wifi_key *key) {
  if (key->cipher == PBL_WIFI_CIPHER_NONE || key->cipher >= PBL_ARRAY_SIZE(s_suites) ||
      key->key_len > PBL_WIFI_KEY_MAX) {
    return -EINVAL;
  }

  if (s_state.ap) {
    if (key->pairwise && key->addr == nullptr) {
      return -EINVAL;
    }
    return wifi_nl_bottom_key(s_suites[key->cipher], key->idx, key->pairwise ? key->addr : nullptr,
                              key->key, key->key_len, nullptr, 0U, !key->pairwise);
  }

  return wifi_nl_bottom_key(s_suites[key->cipher], key->idx,
                            key->pairwise ? s_state.bssid : nullptr, key->key, key->key_len,
                            key->seq, key->seq != nullptr ? 6U : 0U, false);
}

static int prv_set_port(const struct pbl_wifi *wifi, bool open) {
  if (s_state.link != LINK_UP) {
    return open ? -ENOTCONN : 0;
  }

  return wifi_nl_bottom_authorize(s_state.bssid, open);
}

static int prv_send(const struct pbl_wifi *wifi, const struct pbl_wifi_buf *bufs, size_t num_bufs,
                    size_t len) {
  struct prv_state *s = &s_state;
  size_t off = 0U;

  if (len > sizeof(s->frame)) {
    return -EMSGSIZE;
  }

  for (size_t i = 0U; i < num_bufs; i++) {
    memcpy(&s->frame[off], bufs[i].data, bufs[i].len);
    off += bufs[i].len;
  }

  return wifi_nl_bottom_send(s->frame, len) == 0 ? 0 : -EIO;
}

static int prv_recv(const struct pbl_wifi *wifi, void *buf, size_t len) {
  int ret = wifi_nl_bottom_recv(buf, len);

  if (ret == WIFI_NL_NONE) {
    return -EAGAIN;
  }
  if (ret == WIFI_NL_TOO_BIG) {
    return -EMSGSIZE;
  }

  return ret;
}

static int prv_set_power_save(const struct pbl_wifi *wifi, bool enable) {
  return wifi_nl_bottom_power_save(enable);
}

static int prv_set_signal_threshold(const struct pbl_wifi *wifi, int8_t dbm,
                                    uint8_t hysteresis_db) {
  return wifi_nl_bottom_signal_threshold(dbm, hysteresis_db);
}

static int prv_get_link(const struct pbl_wifi *wifi, struct pbl_wifi_link *link) {
  if (s_state.link != LINK_UP) {
    return -ENOTCONN;
  }

  return wifi_nl_bottom_station(s_state.bssid, &link->rssi_dbm, &link->tx_rate_kbps);
}

static int prv_start_ap(const struct pbl_wifi *wifi, const struct pbl_wifi_ap_params *params) {
  struct prv_state *s = &s_state;
  int ret;

  if (s->link != LINK_IDLE || params->pairwise >= PBL_ARRAY_SIZE(s_suites) ||
      params->group >= PBL_ARRAY_SIZE(s_suites)) {
    return (s->link != LINK_IDLE) ? -EBUSY : -EINVAL;
  }

  ret = wifi_nl_bottom_start_ap(params->ssid, params->ssid_len, params->hidden, params->freq_mhz,
                                params->beacon_interval, params->dtim_period, params->head,
                                params->head_len, params->tail, params->tail_len,
                                s_suites[params->pairwise], s_suites[params->group]);
  if (ret == 0) {
    s->ap = true;
  }

  return ret;
}

static int prv_stop_ap(const struct pbl_wifi *wifi) {
  s_state.ap = false;

  return wifi_nl_bottom_stop_ap();
}

static int prv_add_station(const struct pbl_wifi *wifi,
                           const struct pbl_wifi_station_params *params) {
  if (!s_state.ap) {
    return -ENOTCONN;
  }

  return wifi_nl_bottom_new_station(params->addr, params->aid, params->capability,
                                    params->listen_interval, params->rates, params->num_rates,
                                    params->ht_caps, params->mfp);
}

static int prv_remove_station(const struct pbl_wifi *wifi, const uint8_t addr[PBL_WIFI_ADDR_LEN]) {
  if (!s_state.ap) {
    return -ENOTCONN;
  }

  return wifi_nl_bottom_del_station(addr);
}

static int prv_set_station_port(const struct pbl_wifi *wifi, const uint8_t addr[PBL_WIFI_ADDR_LEN],
                                bool open) {
  if (!s_state.ap) {
    return -ENOTCONN;
  }

  return wifi_nl_bottom_authorize(addr, open);
}

static const struct pbl_wifi_ops s_ops = {
  .start = prv_start,
  .stop = prv_stop,
  .get_addr = prv_get_addr,
  .set_addr = prv_set_addr,
  .update_channels = prv_update_channels,
  .scan = prv_scan,
  .connect = prv_connect,
  .disconnect = prv_disconnect,
  .send_mgmt = prv_send_mgmt,
  .auth_done = prv_auth_done,
  .add_key = prv_add_key,
  .set_port = prv_set_port,
  .send = prv_send,
  .recv = prv_recv,
  .set_power_save = prv_set_power_save,
  .set_signal_threshold = prv_set_signal_threshold,
  .get_link = prv_get_link,
  .start_ap = prv_start_ap,
  .stop_ap = prv_stop_ap,
  .add_station = prv_add_station,
  .remove_station = prv_remove_station,
  .set_station_port = prv_set_station_port,
};

PBL_WIFI_STATE_DEFINE(pbl_wifi_nl80211);
const struct pbl_wifi pbl_wifi_nl80211 =
    PBL_WIFI_INIT(pbl_wifi_nl80211, "wifi_nl80211", nullptr, &s_ops);
PBL_DEVICE_REGISTER(pbl_wifi_nl80211, &pbl_wifi_nl80211.dev);
