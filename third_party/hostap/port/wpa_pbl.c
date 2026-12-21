/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "eloop_pbl.h"

#include <errno.h>

#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/thread.h>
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

#include "../wpa_supplicant/config.h"
#include "../wpa_supplicant/wpa_supplicant_i.h"
#include "../wpa_supplicant/scan.h"
// clang-format on

#define IFNAME         "wlan0"
#define SCAN_TIMEOUT_S 15U
#define ETH_HDR_LEN    14U

enum prv_event_type {
  PRV_EVENT_SCAN_DONE,
  PRV_EVENT_CONNECTED,
  PRV_EVENT_DISCONNECTED,
  PRV_EVENT_RX,
};

struct prv_event {
  enum prv_event_type type;
  int status;
  uint16_t reason;
  uint8_t addr[ETH_ALEN];
  size_t len;
  uint8_t data[];
};

// A call made on the event loop for another thread, which waits for it
struct prv_call {
  int (*fn)(struct prv_call *call);
  const uint8_t *ssid;
  size_t ssid_len;
  const char *passphrase;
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
  bool associated;
  bool link;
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

static void prv_set_link(struct prv_state *s, bool up) {
  if (s->link == up) {
    return;
  }

  s->link = up;
  if (s->cb != nullptr && s->cb->link != nullptr) {
    s->cb->link(up, s->arg);
  }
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
      prv_scan_ended(s);
      break;
    case PRV_EVENT_CONNECTED:
      if (ev->status == 0) {
        os_memcpy(s->bssid, ev->addr, ETH_ALEN);
        s->associated = true;
        wpa_supplicant_event(s->ctx, EVENT_ASSOC, &data);
      } else {
        data.assoc_reject.bssid = ev->addr;
        data.assoc_reject.status_code = WLAN_STATUS_UNSPECIFIED_FAILURE;
        wpa_supplicant_event(s->ctx, EVENT_ASSOC_REJECT, &data);
      }
      break;
    case PRV_EVENT_DISCONNECTED:
      s->associated = false;
      prv_set_link(s, false);
      data.deauth_info.addr = s->bssid;
      data.deauth_info.reason_code = ev->reason;
      wpa_supplicant_event(s->ctx, EVENT_DEAUTH, &data);
      break;
    case PRV_EVENT_RX:
      if (s->l2 != nullptr) {
        s->l2->rx_callback(s->l2->rx_callback_ctx, ev->addr, ev->data, ev->len);
      }
      break;
  }

  os_free(ev);
}

static void prv_post_event(enum prv_event_type type, int status, uint16_t reason,
                           const uint8_t *addr, const void *data, size_t len) {
  struct prv_event *ev = os_zalloc(sizeof(*ev) + len);

  if (ev == nullptr) {
    return;
  }

  ev->type = type;
  ev->status = status;
  ev->reason = reason;
  ev->len = len;
  if (addr != nullptr) {
    os_memcpy(ev->addr, addr, ETH_ALEN);
  }
  if (len != 0U) {
    os_memcpy(ev->data, data, len);
  }

  if (eloop_pbl_post(prv_handle_event, ev) != 0) {
    os_free(ev);
  }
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

void pbl_wpa_report_connected(int status, const uint8_t bssid[PBL_WIFI_ADDR_LEN]) {
  prv_post_event(PRV_EVENT_CONNECTED, status, 0U, bssid, nullptr, 0U);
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
  if (pbl_wifi_get_addr(s->wifi, s->addr) != 0) {
    return nullptr;
  }

  return s;
}

static void prv_drv_deinit(void *priv) {
  struct prv_state *s = priv;

  eloop_cancel_timeout(prv_scan_timeout, s, nullptr);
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
                   WPA_DRIVER_CAPA_KEY_MGMT_WPA_PSK | WPA_DRIVER_CAPA_KEY_MGMT_WPA2_PSK;
  capa->enc = WPA_DRIVER_CAPA_ENC_CCMP;
  capa->auth = WPA_DRIVER_AUTH_OPEN;
  capa->max_scan_ssids = 1;

  return 0;
}

static int prv_drv_scan(void *priv, struct wpa_driver_scan_params *params) {
  struct prv_state *s = priv;
  struct pbl_wifi_scan_params scan = {0};
  int ret;

  if (params->num_ssids > 0U && params->ssids[0].ssid_len > 0U) {
    scan.ssid = params->ssids[0].ssid;
    scan.ssid_len = params->ssids[0].ssid_len;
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
    .mfp = params->mgmt_frame_protection != NO_MGMT_FRAME_PROTECTION,
    .ies = params->wpa_ie,
    .ies_len = params->wpa_ie_len,
  };

  if (params->ssid_len > sizeof(s->ssid)) {
    return -1;
  }

  os_memcpy(s->ssid, params->ssid, params->ssid_len);
  s->ssid_len = params->ssid_len;

  return (pbl_wifi_connect(s->wifi, &connect) == 0) ? 0 : -1;
}

static int prv_drv_deauthenticate(void *priv, const u8 *addr, u16 reason_code) {
  struct prv_state *s = priv;

  s->associated = false;
  prv_set_link(s, false);

  return (pbl_wifi_disconnect(s->wifi, reason_code) == 0) ? 0 : -1;
}

static int prv_drv_set_key(void *priv, struct wpa_driver_set_key_params *params) {
  struct prv_state *s = priv;
  struct pbl_wifi_key key = {
    .idx = (uint8_t)params->key_idx,
    .pairwise = (params->key_flag & KEY_FLAG_PAIRWISE) != 0,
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

  return (s->wpa_s != nullptr) ? 0 : -EIO;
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

static int prv_do_disconnect(struct prv_call *call) {
  struct prv_state *s = &s_state;

  if (s->wpa_s == nullptr) {
    return -ENETDOWN;
  }

  wpas_request_disconnection(s->wpa_s);
  (void)wpa_supplicant_remove_all_networks(s->wpa_s);

  return 0;
}

static int prv_do_connect(struct prv_call *call) {
  struct prv_state *s = &s_state;
  char hex[2U * SSID_MAX_LEN + 1U];
  struct wpa_ssid *ssid;
  int ret = -EINVAL;

  if (s->wpa_s == nullptr) {
    return -ENETDOWN;
  }

  (void)wpa_supplicant_remove_all_networks(s->wpa_s);

  ssid = wpa_supplicant_add_network(s->wpa_s);
  if (ssid == nullptr) {
    return -ENOMEM;
  }

  (void)wpa_snprintf_hex(hex, sizeof(hex), call->ssid, call->ssid_len);
  if (wpa_config_set(ssid, "ssid", hex, 0) != 0) {
    goto fail;
  }

  if (call->passphrase == nullptr) {
    if (wpa_config_set(ssid, "key_mgmt", "NONE", 0) != 0) {
      goto fail;
    }
  } else {
    const size_t len = os_strlen(call->passphrase);
    char *value = os_malloc(len + 3U);

    if (value == nullptr) {
      ret = -ENOMEM;
      goto fail;
    }
    (void)os_snprintf(value, len + 3U, "\"%s\"", call->passphrase);
    ret = wpa_config_set(ssid, "psk", value, 0);
    bin_clear_free(value, len + 3U);
    if (ret != 0) {
      ret = -EINVAL;
      goto fail;
    }
    wpa_config_update_psk(ssid);
  }

  wpa_supplicant_select_network(s->wpa_s, ssid);

  return 0;

fail:
  (void)wpa_supplicant_remove_all_networks(s->wpa_s);
  return ret;
}

static int prv_do_scan(struct prv_call *call) {
  struct prv_state *s = &s_state;

  if (s->wpa_s == nullptr) {
    return -ENETDOWN;
  }

  s->wpa_s->scan_req = MANUAL_SCAN_REQ;
  wpa_supplicant_req_scan(s->wpa_s, 0, 0);

  return 0;
}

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

int pbl_wpa_start(const struct pbl_wifi *wifi, const struct pbl_wpa_callbacks *cb, void *arg) {
  struct prv_state *s = &s_state;
  struct prv_call call = {.fn = prv_do_start};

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

int pbl_wpa_connect(const uint8_t *ssid, size_t ssid_len, const char *passphrase) {
  struct prv_call call = {
    .fn = prv_do_connect,
    .ssid = ssid,
    .ssid_len = ssid_len,
    .passphrase = passphrase,
  };

  if (ssid_len == 0U || ssid_len > SSID_MAX_LEN) {
    return -EINVAL;
  }

  return prv_call(&call);
}

int pbl_wpa_disconnect(void) {
  struct prv_call call = {.fn = prv_do_disconnect};

  return prv_call(&call);
}

int pbl_wpa_scan(void) {
  struct prv_call call = {.fn = prv_do_scan};

  return prv_call(&call);
}
