/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/net/wifi.h>
#include <pbl/kernel/assert.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_wifi, CONFIG_DRIVER_WIFI_LOG_LEVEL);

PBL_DEVICE_CLASS_DEFINE(pbl_wifi_class, "wifi");

static void prv_lock(const struct pbl_wifi *wifi) {
  PBL_ASSERTN(pbl_device_is_ready(&wifi->dev));
  pbl_mutex_lock(&wifi->state->lock, PBL_FOREVER);
}

static void prv_unlock(const struct pbl_wifi *wifi) {
  pbl_mutex_unlock(&wifi->state->lock);
}

// Lock a started controller
static int prv_lock_started(const struct pbl_wifi *wifi) {
  prv_lock(wifi);

  if (!wifi->state->started) {
    prv_unlock(wifi);
    return -ENETDOWN;
  }

  return 0;
}

int pbl_wifi_dev_init(const struct pbl_device *dev) {
  const struct pbl_wifi *wifi = PBL_CONTAINER_OF(dev, const struct pbl_wifi, dev);

  wifi->state->cb = nullptr;
  wifi->state->started = false;

  if (wifi->ops->init != nullptr) {
    return wifi->ops->init(wifi);
  }

  return 0;
}

int pbl_wifi_set_callbacks(const struct pbl_wifi *wifi, const struct pbl_wifi_callbacks *cb,
                           void *arg) {
  prv_lock(wifi);
  if (wifi->state->started) {
    prv_unlock(wifi);
    return -EBUSY;
  }
  wifi->state->cb = cb;
  wifi->state->arg = arg;
  prv_unlock(wifi);

  return 0;
}

int pbl_wifi_start(const struct pbl_wifi *wifi) {
  int ret;

  prv_lock(wifi);

  if (wifi->state->started) {
    prv_unlock(wifi);
    return -EALREADY;
  }

  ret = wifi->ops->start(wifi);
  if (ret == 0) {
    wifi->state->started = true;
  }

  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_stop(const struct pbl_wifi *wifi) {
  int ret;

  prv_lock(wifi);

  if (!wifi->state->started) {
    prv_unlock(wifi);
    return -EALREADY;
  }

  wifi->state->started = false;
  ret = wifi->ops->stop(wifi);

  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_get_addr(const struct pbl_wifi *wifi, uint8_t addr[PBL_WIFI_ADDR_LEN]) {
  int ret;

  ret = prv_lock_started(wifi);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->get_addr(wifi, addr);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_scan(const struct pbl_wifi *wifi, const struct pbl_wifi_scan_params *params) {
  static const struct pbl_wifi_scan_params s_any;
  int ret;

  if (params != nullptr && params->ssid_len > PBL_WIFI_SSID_MAX) {
    return -EINVAL;
  }

  ret = prv_lock_started(wifi);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->scan(wifi, (params != nullptr) ? params : &s_any);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_connect(const struct pbl_wifi *wifi, const struct pbl_wifi_connect_params *params) {
  int ret;

  if (params->ssid_len == 0U || params->ssid_len > PBL_WIFI_SSID_MAX) {
    return -EINVAL;
  }

  ret = prv_lock_started(wifi);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->connect(wifi, params);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_disconnect(const struct pbl_wifi *wifi, uint16_t reason) {
  int ret;

  ret = prv_lock_started(wifi);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->disconnect(wifi, reason);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_add_key(const struct pbl_wifi *wifi, const struct pbl_wifi_key *key) {
  int ret;

  if (key->key_len == 0U || key->key_len > PBL_WIFI_KEY_MAX) {
    return -EINVAL;
  }

  ret = prv_lock_started(wifi);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->add_key(wifi, key);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_set_port(const struct pbl_wifi *wifi, bool open) {
  int ret;

  ret = prv_lock_started(wifi);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->set_port(wifi, open);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_send(const struct pbl_wifi *wifi, const struct pbl_wifi_buf *bufs, size_t num_bufs) {
  size_t len = 0U;
  int ret;

  for (size_t i = 0U; i < num_bufs; i++) {
    if (bufs[i].len > PBL_WIFI_FRAME_MAX - len) {
      return -EMSGSIZE;
    }
    len += bufs[i].len;
  }

  if (len < PBL_WIFI_HDR_LEN) {
    return -EMSGSIZE;
  }

  ret = prv_lock_started(wifi);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->send(wifi, bufs, num_bufs, len);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_recv(const struct pbl_wifi *wifi, void *buf, size_t len) {
  int ret;

  ret = prv_lock_started(wifi);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->recv(wifi, buf, len);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_set_power_save(const struct pbl_wifi *wifi, bool enable) {
  int ret;

  if (wifi->ops->set_power_save == nullptr) {
    return -ENOSYS;
  }

  ret = prv_lock_started(wifi);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->set_power_save(wifi, enable);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_set_listen_interval(const struct pbl_wifi *wifi, uint16_t beacons) {
  int ret;

  if (wifi->ops->set_listen_interval == nullptr) {
    return -ENOSYS;
  }

  ret = prv_lock_started(wifi);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->set_listen_interval(wifi, beacons);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_get_rssi(const struct pbl_wifi *wifi, int8_t *rssi_dbm) {
  int ret;

  if (wifi->ops->get_rssi == nullptr) {
    return -ENOSYS;
  }

  ret = prv_lock_started(wifi);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->get_rssi(wifi, rssi_dbm);
  prv_unlock(wifi);

  return ret;
}

void pbl_wifi_report_rx(const struct pbl_wifi *wifi) {
  const struct pbl_wifi_callbacks *cb = wifi->state->cb;

  if (cb != nullptr && cb->rx_ready != nullptr) {
    cb->rx_ready(wifi, wifi->state->arg);
  }
}

void pbl_wifi_report_scan_result(const struct pbl_wifi *wifi, const struct pbl_wifi_bss *bss) {
  const struct pbl_wifi_callbacks *cb = wifi->state->cb;

  if (cb != nullptr && cb->scan_result != nullptr) {
    cb->scan_result(wifi, bss, wifi->state->arg);
  }
}

void pbl_wifi_report_scan_done(const struct pbl_wifi *wifi, int status) {
  const struct pbl_wifi_callbacks *cb = wifi->state->cb;

  if (cb != nullptr && cb->scan_done != nullptr) {
    cb->scan_done(wifi, status, wifi->state->arg);
  }
}

void pbl_wifi_report_connected(const struct pbl_wifi *wifi, int status,
                               const uint8_t bssid[PBL_WIFI_ADDR_LEN]) {
  const struct pbl_wifi_callbacks *cb = wifi->state->cb;

  if (cb != nullptr && cb->connected != nullptr) {
    cb->connected(wifi, status, bssid, wifi->state->arg);
  }
}

void pbl_wifi_report_disconnected(const struct pbl_wifi *wifi, uint16_t reason) {
  const struct pbl_wifi_callbacks *cb = wifi->state->cb;

  if (cb != nullptr && cb->disconnected != nullptr) {
    cb->disconnected(wifi, reason, wifi->state->arg);
  }
}
