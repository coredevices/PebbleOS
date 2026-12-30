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

// Frames taken per run, so timers and callers get the lock in between
#define RX_BUDGET 16U

#define IE_SSID      0U
#define CAP_PRIVACY  0x0010U
#define ETHERTYPE_AT 12U

static struct pbl_net__if *s_nif;
static PBL_MUTEX_DEFINE(s_lock);
static bool s_started;
static bool s_power_save;
static uint16_t s_listen_interval;
// Held while a network is given to the callback, so that none follows the end of the scan
static PBL_MUTEX_DEFINE(s_scan_lock);
static pbl_net_wifi_scan_cb s_scan_cb;
static void *s_scan_arg;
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
      .secure = (bss->capability & CAP_PRIVACY) != 0U,
    };

    memcpy(result.bssid, bss->bssid, sizeof(result.bssid));
    for (size_t i = 0U; i + 2U <= bss->ies_len; i += 2U + bss->ies[i + 1U]) {
      const size_t len = bss->ies[i + 1U];

      if (i + 2U + len > bss->ies_len) {
        break;
      }
      if (bss->ies[i] == IE_SSID && len <= sizeof(result.ssid)) {
        memcpy(result.ssid, &bss->ies[i + 2U], len);
        result.ssid_len = len;
        break;
      }
    }

    s_scan_cb(&result, s_scan_arg);
  }

  pbl_mutex_unlock(&s_scan_lock);
}

static void prv_scan_done(const struct pbl_wifi *wifi, int status, void *arg) {
  pbl_wpa_report_scan_done(status);
}

static void prv_connected(const struct pbl_wifi *wifi, int status,
                          const uint8_t bssid[PBL_WIFI_ADDR_LEN], void *arg) {
  pbl_wpa_report_connected(status, bssid);
}

static void prv_disconnected(const struct pbl_wifi *wifi, uint16_t reason, void *arg) {
  pbl_wpa_report_disconnected(reason);
}

static const struct pbl_wifi_callbacks s_wifi_callbacks = {
  .rx_ready = prv_rx_ready,
  .scan_result = prv_scan_result,
  .scan_done = prv_scan_done,
  .connected = prv_connected,
  .disconnected = prv_disconnected,
};

static void prv_link(bool up, void *arg) {
  if (!pbl_net__lock()) {
    return;
  }

  pbl_net__link_changed(s_nif, up);
  pbl_net__unlock();
}

static void prv_wpa_scan_done(void *arg) {
  prv_scan_end();
}

static const struct pbl_wpa_callbacks s_wpa_callbacks = {
  .link = prv_link,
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
  }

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
    prv_scan_end();
  }

  pbl_mutex_unlock(&s_lock);

  return ret;
}

int pbl_net_wifi_scan(pbl_net_wifi_scan_cb cb, void *arg) {
  int ret = 0;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  pbl_mutex_lock(&s_scan_lock, PBL_FOREVER);

  if (!s_started) {
    ret = -ENETDOWN;
  } else if (s_scan_cb != nullptr) {
    ret = -EBUSY;
  } else {
    s_scan_arg = arg;
    s_scan_cb = cb;
  }

  pbl_mutex_unlock(&s_scan_lock);

  if (ret == 0) {
    ret = pbl_wpa_scan();
    if (ret != 0) {
      pbl_mutex_lock(&s_scan_lock, PBL_FOREVER);
      s_scan_cb = nullptr;
      pbl_mutex_unlock(&s_scan_lock);
    }
  }

  pbl_mutex_unlock(&s_lock);

  return ret;
}

int pbl_net_wifi_connect(const char *ssid, const char *passphrase) {
  int ret = -ENETDOWN;

  if (ssid == nullptr || ssid[0] == '\0' || strlen(ssid) > PBL_NET_WIFI_SSID_MAX) {
    return -EINVAL;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  if (s_started) {
    ret = pbl_wpa_connect((const uint8_t *)ssid, strlen(ssid), passphrase);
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
