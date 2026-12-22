/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "regdom.h"

#include <errno.h>
#include <string.h>

#include <pbl/drivers/net/wifi.h>
#include <pbl/kernel/assert.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_wifi, CONFIG_DRIVER_WIFI_LOG_LEVEL);

PBL_DEVICE_CLASS_DEFINE(pbl_wifi_class, "wifi");

static_assert(sizeof(CONFIG_WIFI_COUNTRY) == 3U);

#define STEP_2G4_MHZ 5U
#define STEP_5G_MHZ  20U
#define BASE_5G_MHZ  5000U

#define IE_RSN    48U
#define IE_VENDOR 221U

#define CAPA_PRIVACY PBL_BIT(4)

#define SUITE_LEN   4U
#define RSN_VERSION 1U
#define OUI_RSN     0x000facU
#define OUI_WPA     0x0050f2U
#define WPA_IE_TYPE 1U

// Kinds of authentication and key management
#define AKM_ENTERPRISE PBL_BIT(0)
#define AKM_PSK        PBL_BIT(1)
#define AKM_SAE        PBL_BIT(2)
#define AKM_OWE        PBL_BIT(3)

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
  memcpy(wifi->state->country, CONFIG_WIFI_COUNTRY, sizeof(wifi->state->country));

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

int pbl_wifi_set_addr(const struct pbl_wifi *wifi, const uint8_t *addr) {
  static const uint8_t s_none[PBL_WIFI_ADDR_LEN];
  int ret = -EBUSY;

  if (addr != nullptr && ((addr[0] & 1U) != 0U || memcmp(addr, s_none, PBL_WIFI_ADDR_LEN) == 0)) {
    return -EINVAL;
  }

  if (wifi->ops->set_addr == nullptr) {
    return -ENOSYS;
  }

  prv_lock(wifi);
  if (!wifi->state->started) {
    ret = wifi->ops->set_addr(wifi, addr);
  }
  prv_unlock(wifi);

  return ret;
}

static const struct pbl_wifi__country *prv_find_country(const char country[2]) {
  for (size_t i = 0U; i < pbl_wifi__num_countries; i++) {
    if (memcmp(pbl_wifi__countries[i].code, country, 2U) == 0) {
      return &pbl_wifi__countries[i];
    }
  }

  return nullptr;
}

int pbl_wifi_set_country(const struct pbl_wifi *wifi, const char *country) {
  struct pbl_wifi_state *s = wifi->state;
  char old[sizeof(s->country)];
  int ret = 0;

  if (strlen(country) != sizeof(s->country) || prv_find_country(country) == nullptr) {
    return -EINVAL;
  }

  prv_lock(wifi);

  memcpy(old, s->country, sizeof(old));
  memcpy(s->country, country, sizeof(s->country));

  if (s->started) {
    ret = (wifi->ops->update_channels != nullptr) ? wifi->ops->update_channels(wifi) : -EBUSY;
    if (ret != 0) {
      memcpy(s->country, old, sizeof(s->country));
    }
  }

  prv_unlock(wifi);

  return ret;
}

void pbl_wifi_get_country(const struct pbl_wifi *wifi, char country[3]) {
  prv_lock(wifi);
  memcpy(country, wifi->state->country, sizeof(wifi->state->country));
  prv_unlock(wifi);
  country[2] = '\0';
}

size_t pbl_wifi_get_channels(const struct pbl_wifi *wifi,
                             struct pbl_wifi_chan chans[PBL_WIFI_CHANS_MAX]) {
  const struct pbl_wifi__country *country;
  const uint8_t *domain;
  size_t n = 0U;

  prv_lock(wifi);
  country = prv_find_country(wifi->state->country);
  prv_unlock(wifi);

  if (country == nullptr) {
    return 0U;
  }

  domain = pbl_wifi__domains[country->domain];

  for (size_t i = 0U; i < PBL_WIFI__NUM_RANGES; i++) {
    const struct pbl_wifi__range *range = &pbl_wifi__ranges[i];
    const uint16_t step = (range->first_mhz < BASE_5G_MHZ) ? STEP_2G4_MHZ : STEP_5G_MHZ;

    if (domain[i] == 0U) {
      continue;
    }

    for (uint16_t freq = range->first_mhz; freq <= range->last_mhz; freq += step) {
      chans[n++] = (struct pbl_wifi_chan){
        .freq_mhz = freq,
        .power_dbm = domain[i] & PBL_WIFI__DOMAIN_POWER,
        .passive = (domain[i] & PBL_WIFI__DOMAIN_PASSIVE) != 0U,
      };
    }
  }

  return n;
}

const uint8_t *pbl_wifi_find_ie(const uint8_t *ies, size_t ies_len, uint8_t id, size_t *len) {
  size_t pos = 0U;

  while (pos + 2U <= ies_len && pos + 2U + ies[pos + 1U] <= ies_len) {
    if (ies[pos] == id) {
      *len = ies[pos + 1U];
      return &ies[pos + 2U];
    }
    pos += 2U + ies[pos + 1U];
  }

  return nullptr;
}

static uint32_t prv_akm(uint32_t suite) {
  switch (suite & 0xffU) {
    case 1U:
    case 3U:
    case 5U:
    case 11U:
    case 12U:
    case 13U:
      return AKM_ENTERPRISE;
    case 2U:
    case 4U:
    case 6U:
      return AKM_PSK;
    case 8U:
    case 9U:
    case 24U:
    case 25U:
      return AKM_SAE;
    case 18U:
      return AKM_OWE;
    default:
      return 0U;
  }
}

// The kinds of authentication of an RSN element or, past its type, a WPA one: a version, the
// group cipher, a list of pairwise ciphers and one of authentication suites
static uint32_t prv_parse_akms(const uint8_t *ie, size_t len, uint32_t oui) {
  uint32_t akms = 0U;
  size_t pos = 2U + SUITE_LEN;
  size_t num;

  if (len < 2U || pbl_get_le16(ie) != RSN_VERSION) {
    return 0U;
  }

  // What is left out has a default, the authentication server
  if (pos + 2U > len) {
    return AKM_ENTERPRISE;
  }
  pos += 2U + pbl_get_le16(&ie[pos]) * SUITE_LEN;
  if (pos + 2U > len) {
    return (pos == len) ? AKM_ENTERPRISE : 0U;
  }

  num = pbl_get_le16(&ie[pos]);
  pos += 2U;
  for (; num > 0U && pos + SUITE_LEN <= len; num--, pos += SUITE_LEN) {
    const uint32_t suite = pbl_get_be32(&ie[pos]);

    if ((suite >> 8) == oui) {
      akms |= prv_akm(suite);
    }
  }

  return akms;
}

enum pbl_wifi_security pbl_wifi_get_security(const struct pbl_wifi_bss *bss) {
  const uint8_t *ies = bss->ies;
  const uint8_t *ie;
  size_t len;
  uint32_t akms;

  ie = pbl_wifi_find_ie(ies, bss->ies_len, IE_RSN, &len);
  if (ie != nullptr) {
    akms = prv_parse_akms(ie, len, OUI_RSN);

    if ((akms & AKM_SAE) != 0U) {
      return ((akms & AKM_PSK) != 0U) ? PBL_WIFI_SECURITY_WPA2_WPA3 : PBL_WIFI_SECURITY_WPA3_SAE;
    }
    if ((akms & AKM_PSK) != 0U) {
      return PBL_WIFI_SECURITY_WPA2_PSK;
    }
    if ((akms & AKM_OWE) != 0U) {
      return PBL_WIFI_SECURITY_OWE;
    }
    return ((akms & AKM_ENTERPRISE) != 0U) ? PBL_WIFI_SECURITY_ENTERPRISE
                                           : PBL_WIFI_SECURITY_UNKNOWN;
  }

  while ((ie = pbl_wifi_find_ie(ies, bss->ies_len - (size_t)(ies - bss->ies), IE_VENDOR, &len)) !=
         nullptr) {
    if (len > SUITE_LEN && pbl_get_be32(ie) == ((OUI_WPA << 8) | WPA_IE_TYPE)) {
      akms = prv_parse_akms(&ie[SUITE_LEN], len - SUITE_LEN, OUI_WPA);

      if ((akms & AKM_PSK) != 0U) {
        return PBL_WIFI_SECURITY_WPA_PSK;
      }
      return ((akms & AKM_ENTERPRISE) != 0U) ? PBL_WIFI_SECURITY_ENTERPRISE
                                             : PBL_WIFI_SECURITY_UNKNOWN;
    }
    ies = &ie[len];
  }

  return ((bss->capability & CAPA_PRIVACY) != 0U) ? PBL_WIFI_SECURITY_WEP : PBL_WIFI_SECURITY_OPEN;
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

int pbl_wifi_send_mgmt(const struct pbl_wifi *wifi, const uint8_t *frame, size_t len) {
  int ret;

  if (wifi->ops->send_mgmt == nullptr) {
    return -ENOSYS;
  }

  ret = prv_lock_started(wifi);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->send_mgmt(wifi, frame, len);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_auth_done(const struct pbl_wifi *wifi, uint16_t status) {
  int ret;

  if (wifi->ops->auth_done == nullptr) {
    return -ENOSYS;
  }

  ret = prv_lock_started(wifi);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->auth_done(wifi, status);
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

int pbl_wifi_set_signal_threshold(const struct pbl_wifi *wifi, int8_t dbm, uint8_t hysteresis_db) {
  int ret;

  if (wifi->ops->set_signal_threshold == nullptr) {
    return -ENOSYS;
  }

  ret = prv_lock_started(wifi);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->set_signal_threshold(wifi, dbm, hysteresis_db);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_get_link(const struct pbl_wifi *wifi, struct pbl_wifi_link *link) {
  int ret;

  if (wifi->ops->get_link == nullptr) {
    return -ENOSYS;
  }

  ret = prv_lock_started(wifi);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->get_link(wifi, link);
  prv_unlock(wifi);

  return ret;
}

static int prv_ap_call(const struct pbl_wifi *wifi, bool has) {
  if (!has || wifi->ops->start_ap == nullptr) {
    return -ENOSYS;
  }

  return prv_lock_started(wifi);
}

int pbl_wifi_start_ap(const struct pbl_wifi *wifi, const struct pbl_wifi_ap_params *params) {
  int ret;

  if (params->ssid_len == 0U || params->ssid_len > PBL_WIFI_SSID_MAX || params->head == nullptr) {
    return -EINVAL;
  }

  ret = prv_ap_call(wifi, wifi->ops->send_mgmt != nullptr);
  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->start_ap(wifi, params);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_stop_ap(const struct pbl_wifi *wifi) {
  int ret = prv_ap_call(wifi, wifi->ops->stop_ap != nullptr);

  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->stop_ap(wifi);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_add_station(const struct pbl_wifi *wifi,
                         const struct pbl_wifi_station_params *params) {
  int ret = prv_ap_call(wifi, wifi->ops->add_station != nullptr);

  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->add_station(wifi, params);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_remove_station(const struct pbl_wifi *wifi, const uint8_t addr[PBL_WIFI_ADDR_LEN]) {
  int ret = prv_ap_call(wifi, wifi->ops->remove_station != nullptr);

  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->remove_station(wifi, addr);
  prv_unlock(wifi);

  return ret;
}

int pbl_wifi_set_station_port(const struct pbl_wifi *wifi, const uint8_t addr[PBL_WIFI_ADDR_LEN],
                              bool open) {
  int ret = prv_ap_call(wifi, wifi->ops->set_station_port != nullptr);

  if (ret != 0) {
    return ret;
  }

  ret = wifi->ops->set_station_port(wifi, addr, open);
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

void pbl_wifi_report_auth_required(const struct pbl_wifi *wifi,
                                   const uint8_t bssid[PBL_WIFI_ADDR_LEN]) {
  const struct pbl_wifi_callbacks *cb = wifi->state->cb;

  if (cb != nullptr && cb->auth_required != nullptr) {
    cb->auth_required(wifi, bssid, wifi->state->arg);
  }
}

void pbl_wifi_report_mgmt(const struct pbl_wifi *wifi, const uint8_t *frame, size_t len) {
  const struct pbl_wifi_callbacks *cb = wifi->state->cb;

  if (cb != nullptr && cb->mgmt != nullptr) {
    cb->mgmt(wifi, frame, len, wifi->state->arg);
  }
}

void pbl_wifi_report_signal(const struct pbl_wifi *wifi, bool low, int8_t rssi_dbm) {
  const struct pbl_wifi_callbacks *cb = wifi->state->cb;

  if (cb != nullptr && cb->signal != nullptr) {
    cb->signal(wifi, low, rssi_dbm, wifi->state->arg);
  }
}

void pbl_wifi_report_connected(const struct pbl_wifi *wifi,
                               const struct pbl_wifi_connect_result *result) {
  const struct pbl_wifi_callbacks *cb = wifi->state->cb;

  if (cb != nullptr && cb->connected != nullptr) {
    cb->connected(wifi, result, wifi->state->arg);
  }
}

void pbl_wifi_report_disconnected(const struct pbl_wifi *wifi, uint16_t reason) {
  const struct pbl_wifi_callbacks *cb = wifi->state->cb;

  if (cb != nullptr && cb->disconnected != nullptr) {
    cb->disconnected(wifi, reason, wifi->state->arg);
  }
}

void pbl_wifi_report_mgmt_sent(const struct pbl_wifi *wifi, const uint8_t *frame, size_t len,
                               bool ack) {
  const struct pbl_wifi_callbacks *cb = wifi->state->cb;

  if (cb != nullptr && cb->mgmt_sent != nullptr) {
    cb->mgmt_sent(wifi, frame, len, ack, wifi->state->arg);
  }
}
