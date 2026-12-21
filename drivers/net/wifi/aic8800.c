/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/net/wifi/aic8800.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_wifi_aic8800, CONFIG_DRIVER_WIFI_LOG_LEVEL);

#define SDIO_VENDOR 0xc8a1U
#define SDIO_CLOCK  50000000U
#define SDIO_BLKSZ  512U
#define SDIO_FN     1U

#define F0_PAD_CTRL 0xf2U
#define PAD_CTRL    0x7fU

#define F1_INTR_ENABLE     0x00U
#define F1_INTR_PENDING    0x01U
#define F1_WAKEUP          0x02U
#define F1_FLOW_CTRL       0x03U
#define F1_STATUS          0x04U
#define F1_BYTEMODE_LEN    0x05U
#define F1_BYTEMODE_ENABLE 0x07U
#define F1_RD_FIFO         0x0fU
#define F1_WR_FIFO         0x10U

#define WAKEUP_PENDING     0x01U
#define WAKEUP_ALLOW_SLEEP 0x02U
#define WAKEUP_REQUEST     0x11U

#define INTR_ALL          0x07U
#define INTR_PENDING_SOFT PBL_BIT(0)
#define STATUS_OTHER      PBL_BIT(7)
#define STATUS_LEN        PBL_GENMASK(6, 0)
#define STATUS_BYTEMODE   120U

#define BUS_HDR_LEN  4U
#define BUS_TAIL_LEN 32U
#define TYPE_DATA_TX 0x01U
#define TYPE_CFG     PBL_BIT(4)
#define TYPE_MSG     0x11U

#define MSG_HDR_LEN     8U
#define MSG_TX_OFFSET   8U
#define MSG_RX_OFFSET   4U
#define MSG_PATTERN_LEN 4U
#define MSG_PARAM_MAX   1040U
#define MSG_TIMEOUT_MS  5000U
#define MSG_SRC         100U
#define STALE_RX_MS     20U
// How long the controller is kept awake after the last transfer
#define PS_ACTIVE_MS 30U
// It drops the permission to sleep when it wakes by itself: how often the permission is renewed
#define PS_ALLOW_MS      1000U
#define WAKE_TRIES       50U
#define WAKE_POLL_US     200U
#define PROBE_TIMEOUT_MS 200U
#define REBOOT_MS        300U
#define ATTACH_TRIES     3U
#define POWER_ON_MS      50U
#define POWER_OFF_MS     10U
#define POLL_MIN_MS      1U
#define POLL_MAX_MS      10U

#define CREDIT_SIZE      1536U
#define CREDIT_DATA_MIN  2U
#define CREDIT_TRIES     50U
#define CREDIT_FAST      30U
#define CREDIT_MEDIUM    40U
#define CREDIT_FAST_US   200U
#define CREDIT_MEDIUM_MS 2U
#define CREDIT_SLOW_MS   10U

#define TASK_MM    0U
#define TASK_DBG   1U
#define TASK_SCANU 4U
#define TASK_ME    5U
#define TASK_SM    6U

#define MM_RESET_REQ           0x0000U
#define MM_START_REQ           0x0002U
#define MM_VERSION_REQ         0x0004U
#define MM_ADD_IF_REQ          0x0006U
#define MM_KEY_ADD_REQ         0x0024U
#define MM_SET_RF_CALIB_REQ    0x0069U
#define MM_GET_MAC_ADDR_REQ    0x0073U
#define MM_GET_STA_INFO_REQ    0x0075U
#define MM_SET_TXPWR_LVL_REQ   0x0077U
#define MM_SET_STACK_START_REQ 0x007bU
#define MM_SET_PS_MODE_REQ     0x0031U

#define DBG_MEM_READ_REQ        0x0400U
#define DBG_MEM_WRITE_REQ       0x0402U
#define DBG_MEM_BLOCK_WRITE_REQ 0x040bU
#define DBG_START_APP_REQ       0x040dU

#define SCANU_START_REQ        0x1000U
#define SCANU_START_CFM        0x1001U
#define SCANU_RESULT_IND       0x1004U
#define SCANU_START_CFM_ACCEPT 0x1009U

#define ME_CONFIG_REQ           0x1400U
#define ME_CHAN_CONFIG_REQ      0x1402U
#define ME_SET_CONTROL_PORT_REQ 0x1404U
#define ME_SET_LP_LEVEL_REQ     0x1415U

#define SM_CONNECT_REQ 0x1800U
#define SM_CONNECT_IND 0x1802U

#define SM_DISCONNECT_REQ 0x1803U
#define SM_DISCONNECT_IND 0x1805U

#define MM_CFG_RSSI_REQ    0x0056U
#define MM_RSSI_STATUS_IND 0x0057U
#define MM_CFG_RSSI_CFM    0x0086U

#define SM_EXTERNAL_AUTH_REQUIRED_IND 0x1806U
#define SM_EXTERNAL_AUTH_REQUIRED_RSP 0x1807U

#define CONNECT_IND_LEN      852U
#define CONNECT_IND_REQ_LEN  14U
#define CONNECT_IND_RESP_LEN 16U
#define CONNECT_IND_IES      20U
#define CONNECT_IND_IES_MAX  800U
#define CONNECT_IND_FREQ     824U
#define AUTH_IND_BSSID       34U

#define CHIP_ID_ADDR  0x40500000U
#define CHIP_REV_MASK PBL_GENMASK(5, 0)
#define CHIP_REV_U02  0x03U
#define CHIP_REV_U03  0x07U
#define CHIP_H_MASK   PBL_GENMASK(7, 6)

#define FW_ADDR          0x00120000U
#define FW_CHUNK         1024U
#define FW_PATCH_PTR     0x0198U
#define FW_PATCH_MAGIC1  0x48435450U
#define FW_PATCH_MAGIC2  0x50544348U
#define FW_PATCH_PAIRS   0x0016f800U
#define FW_PATCH_BAND    0x00b4U
#define FW_PATCH_BAND_5G 0xf3010001U
#define BOOT_AUTO        1U
#define BOOT_REBOOT      3U
#define BOOT_DELAY_MS    100U

#define VIF_STA 0U
#define STA_ANY 0xffU

#define BAND_2G4 0U
#define BAND_5G  1U

#define CHAN_NO_IR  PBL_BIT(0)
#define BASE_5G_MHZ 5000U

#define CHAN_DEF_LEN 6U
#define CHAN_2G4_MAX 14U
#define CHAN_5G_MAX  28U
#define SCAN_CHAN    42U
#define SCAN_SSID    3U
#define SSID_LEN     33U

#define CONNECT_PORT_HOST   PBL_BIT(0)
#define CONNECT_PORT_NO_ENC PBL_BIT(1)
#define CONNECT_DISABLE_HT  PBL_BIT(2)
#define CONNECT_WPA         PBL_BIT(3)
#define CONNECT_MFP         PBL_BIT(4)
#define CONNECT_REASSOC     PBL_BIT(5)
#define CONNECT_IE_MAX      256U

#define ETHERTYPE_EAPOL 0x888eU

#define HOSTDESC_LEN 28U
#define AC_BE        1U
#define AC_VO        3U
#define TID_NONE     0xffU
#define TXU_MGMT     PBL_BIT(3)
#define MGMT_MAX     (PBL_WIFI_AIC8800_TX_BUF_SIZE - BUS_HDR_LEN - HOSTDESC_LEN - BUS_TAIL_LEN)

#define RATE_MCS     PBL_GENMASK(6, 0)
#define RATE_BW      PBL_GENMASK(8, 7)
#define RATE_GI      PBL_GENMASK(10, 9)
#define RATE_FORMAT  PBL_GENMASK(13, 11)
#define FORMAT_HT_GF 3U
#define FORMAT_VHT   4U

#define HT_CAP_LDPC   PBL_BIT(0)
#define HT_CAP_40MHZ  PBL_BIT(1)
#define HT_CAP_SGI_20 PBL_BIT(5)
#define HT_CAP_SGI_40 PBL_BIT(6)
#define PHY_BW_40MHZ  1U

#define RX_INFO_LEN       60U
#define RX_STAT_OFFSET    36U
#define RX_FLAGS_OFFSET   48U
#define RX_STAT_CIPHER    PBL_GENMASK(6, 2)
#define RX_STAT_WEP       0x04U
#define RX_STAT_TKIP      0x08U
#define RX_STAT_CCMP      0x0cU
#define RX_FLAG_AMSDU     PBL_BIT(0)
#define RX_FLAG_MPDU      PBL_BIT(1)
#define RX_FLAG_4ADDR     PBL_BIT(2)
#define RX_FLAG_MESH      PBL_BIT(3)
#define RX_FLAG_UPLOAD    PBL_BIT(6)
#define RX_FLAGS_NOT_MSDU (RX_FLAG_AMSDU | RX_FLAG_MPDU | RX_FLAG_4ADDR | RX_FLAG_MESH)

#define FC_TYPE      PBL_GENMASK(3, 2)
#define FC_TYPE_MGMT 0U
#define FC_TYPE_DATA 2U
#define FC_QOS       PBL_BIT(7)
#define FC_NULL      PBL_BIT(6)
#define FC_TO_DS     PBL_BIT(8)
#define FC_FROM_DS   PBL_BIT(9)
#define FC_ORDER     PBL_BIT(15)

#define DOT11_HDR_LEN  24U
#define DOT11_QOS_LEN  2U
#define DOT11_HTC_LEN  4U
#define DOT11_ADDR1    4U
#define DOT11_ADDR2    10U
#define DOT11_ADDR3    16U
#define DOT11_CCMP_LEN 8U
#define DOT11_WEP_LEN  4U
#define LLC_LEN        8U
#define BEACON_FIXED   12U
#define BEACON_CAPA    10U

#define FIFO_HDR_LEN 2U

#if defined(CONFIG_WIFI_AIC8800_FW)
static const uint8_t s_fw[] = {
#embed "aic8800/fmacfw_8800d80_u02.bin"
};
#endif

#if defined(CONFIG_WIFI_AIC8800_FW_H)
static const uint8_t s_fw_h[] = {
#embed "aic8800/fmacfw_8800d80_h_u02.bin"
};
#endif

static const uint8_t s_he_mac[] = {0x00U, 0x00U, 0x02U};
static const uint8_t s_he_phy[] = {0x00U, 0xe0U, 0x2bU, 0x58U, 0x0dU,
                                   0xc0U, 0xcfU, 0x00U, 0x02U, 0x30U};
static const uint8_t s_he_ppe[] = {0x08U, 0x1cU, 0x07U};

static const int8_t s_txpwr[] = {
  // 2.4 GHz: 11b and 11g, 11n MCS0-9, 11ax MCS0-11
  21,
  21,
  21,
  21,
  21,
  21,
  21,
  21,
  19,
  19,
  17,
  17,
  21,
  21,
  21,
  21,
  17,
  17,
  16,
  16,
  15,
  15,
  21,
  21,
  21,
  21,
  17,
  17,
  16,
  16,
  15,
  15,
  14,
  14,
  // 5 GHz: 11a, 11n MCS0-9, 11ax MCS0-11
  -128,
  -128,
  -128,
  -128,
  18,
  18,
  18,
  18,
  16,
  16,
  15,
  15,
  18,
  18,
  18,
  18,
  16,
  16,
  15,
  15,
  14,
  14,
  18,
  18,
  18,
  18,
  16,
  16,
  14,
  14,
  13,
  13,
  12,
  12,
};

// Rates on one stream and a 20 MHz channel, in 100 kbit/s: legacy ones, then HT and VHT with
// the long guard interval, then HE with the shortest one
static const uint16_t s_rates_legacy[] = {10U,  20U,  55U,  110U, 60U,  90U,
                                          120U, 180U, 240U, 360U, 480U, 540U};
static const uint16_t s_rates_ht[] = {65U, 130U, 195U, 260U, 390U, 520U, 585U, 650U, 780U};
static const uint16_t s_rates_he[] = {86U,  172U, 258U,  344U,  516U,  688U,
                                      774U, 860U, 1032U, 1147U, 1290U, 1434U};

static const uint8_t s_llc_snap[] = {0xaa, 0xaa, 0x03, 0x00, 0x00, 0x00};

static inline const struct pbl_wifi_aic8800 *prv_dev(const struct pbl_wifi *wifi) {
  return PBL_CONTAINER_OF(wifi, const struct pbl_wifi_aic8800, wifi);
}

static uint8_t prv_crc8(const uint8_t *data, size_t len) {
  uint8_t crc = 0U;

  for (size_t i = 0U; i < len; i++) {
    crc ^= data[i];
    for (unsigned int bit = 0U; bit < 8U; bit++) {
      crc = ((crc & 0x80U) != 0U) ? (uint8_t)((crc << 1) ^ 0x07U) : (uint8_t)(crc << 1);
    }
  }

  return crc;
}

static int prv_wait_credits(const struct pbl_wifi_aic8800 *dev, uint8_t min) {
  struct pbl_wifi_aic8800_state *s = dev->state;
  uint8_t credits;
  int ret;

  for (unsigned int i = 0U; i < CREDIT_TRIES; i++) {
    ret = pbl_sdio_readb(&s->card, SDIO_FN, F1_FLOW_CTRL, &credits);
    if (ret == 0 && credits > min) {
      return 0;
    }

    if (i < CREDIT_FAST) {
      pbl_busy_wait_us(CREDIT_FAST_US);
    } else if (i < CREDIT_MEDIUM) {
      pbl_sleep_ms(CREDIT_MEDIUM_MS);
    } else {
      pbl_sleep_ms(CREDIT_SLOW_MS);
    }
  }

  return -ENOBUFS;
}

// With tx_lock held
static int prv_wake(const struct pbl_wifi_aic8800 *dev) {
  struct pbl_wifi_aic8800_state *s = dev->state;
  uint8_t val;
  int ret;

  s->active_ms = (uint32_t)pbl_uptime_ms();
  if (!s->asleep) {
    return 0;
  }

  ret = pbl_sdio_writeb(&s->card, SDIO_FN, F1_WAKEUP, WAKEUP_REQUEST);
  if (ret != 0) {
    return ret;
  }

  for (unsigned int i = 0U; i < WAKE_TRIES; i++) {
    ret = pbl_sdio_readb(&s->card, SDIO_FN, F1_WAKEUP, &val);
    if (ret != 0) {
      return ret;
    }
    if ((val & WAKEUP_PENDING) == 0U) {
      s->asleep = false;
      return 0;
    }
    pbl_busy_wait_us(WAKE_POLL_US);
  }

  return -ETIMEDOUT;
}

// Write the packet of len bytes built in the write buffer, with tx_lock held
static int prv_bus_write(const struct pbl_wifi_aic8800 *dev, uint8_t type, size_t len,
                         uint8_t min_credits) {
  struct pbl_wifi_aic8800_state *s = dev->state;
  size_t hdr_len = len - BUS_HDR_LEN;
  size_t total = PBL_DIV_ROUND_UP(len, 4U) * 4U;
  int ret;

  dev->tx[0] = (uint8_t)hdr_len;
  dev->tx[1] = (uint8_t)((hdr_len >> 8) & 0x0fU);
  dev->tx[2] = type;
  dev->tx[3] = prv_crc8(dev->tx, 3U);

  if ((total % SDIO_BLKSZ) != 0U) {
    total = PBL_DIV_ROUND_UP(total + BUS_TAIL_LEN, SDIO_BLKSZ) * SDIO_BLKSZ;
  }
  memset(&dev->tx[len], 0, total - len);

  ret = prv_wake(dev);
  if (ret != 0) {
    return ret;
  }

  ret = prv_wait_credits(dev, min_credits);
  if (ret != 0) {
    return ret;
  }

  return pbl_sdio_write(&s->card, SDIO_FN, F1_WR_FIFO, dev->tx, total, 0U);
}

static int prv_send_msg(const struct pbl_wifi_aic8800 *dev, uint16_t id, uint8_t task,
                        const void *param, size_t len) {
  struct pbl_wifi_aic8800_state *s = dev->state;
  uint8_t *msg = &dev->tx[MSG_TX_OFFSET];
  int ret;

  if (len > MSG_PARAM_MAX) {
    return -EMSGSIZE;
  }

  pbl_mutex_lock(&s->tx_lock, PBL_FOREVER);

  memset(dev->tx, 0, MSG_TX_OFFSET);
  pbl_put_le16(id, &msg[0]);
  pbl_put_le16(task, &msg[2]);
  pbl_put_le16(MSG_SRC, &msg[4]);
  pbl_put_le16((uint16_t)len, &msg[6]);
  if (len > 0U) {
    memcpy(&msg[MSG_HDR_LEN], param, len);
  }

  ret = prv_bus_write(dev, TYPE_MSG, MSG_TX_OFFSET + MSG_HDR_LEN + len, 0U);

  pbl_mutex_unlock(&s->tx_lock);

  return ret;
}

// Send a request and wait for its confirmation, whose parameters land in cfm
static int prv_request_timeout(const struct pbl_wifi_aic8800 *dev, uint16_t id, uint8_t task,
                               const void *param, size_t len, uint16_t cfm_id, void *cfm,
                               size_t cfm_size, uint32_t timeout_ms) {
  struct pbl_wifi_aic8800_state *s = dev->state;
  int ret;

  pbl_mutex_lock(&s->cmd_lock, PBL_FOREVER);

  pbl_sem_reset(&s->cfm);
  s->cfm_buf = cfm;
  s->cfm_size = cfm_size;
  s->cfm_len = -ETIMEDOUT;
  s->cfm_id = cfm_id;

  ret = prv_send_msg(dev, id, task, param, len);
  if (ret == 0) {
    if (s->poll) {
      pbl_sem_give(&s->event);
    }
    (void)pbl_sem_take(&s->cfm, PBL_MSEC(timeout_ms));
    ret = s->cfm_len;
  }

  s->cfm_id = 0xffffU;

  pbl_mutex_unlock(&s->cmd_lock);

  if (ret < 0) {
    return ret;
  }

  return ((size_t)ret < cfm_size) ? -EIO : 0;
}

static int prv_request(const struct pbl_wifi_aic8800 *dev, uint16_t id, uint8_t task,
                       const void *param, size_t len, uint16_t cfm_id, void *cfm, size_t cfm_size) {
  int ret = prv_request_timeout(dev, id, task, param, len, cfm_id, cfm, cfm_size, MSG_TIMEOUT_MS);

  if (ret < 0) {
    PBL_LOG_ERR("request %04x failed (%d)", id, ret);
  }

  return ret;
}

static inline int prv_request_cfm(const struct pbl_wifi_aic8800 *dev, uint16_t id, uint8_t task,
                                  const void *param, size_t len, void *cfm, size_t cfm_size) {
  return prv_request(dev, id, task, param, len, id + 1U, cfm, cfm_size);
}

static int prv_mem_read(const struct pbl_wifi_aic8800 *dev, uint32_t addr, uint32_t *val,
                        uint32_t timeout_ms) {
  uint8_t req[4];
  uint8_t cfm[8];
  int ret;

  pbl_put_le32(addr, req);
  ret = prv_request_timeout(dev, DBG_MEM_READ_REQ, TASK_DBG, req, sizeof(req),
                            DBG_MEM_READ_REQ + 1U, cfm, sizeof(cfm), timeout_ms);
  if (ret != 0) {
    return ret;
  }

  *val = pbl_get_le32(&cfm[4]);

  return 0;
}

static int prv_mem_write(const struct pbl_wifi_aic8800 *dev, uint32_t addr, uint32_t val) {
  uint8_t req[8];

  pbl_put_le32(addr, &req[0]);
  pbl_put_le32(val, &req[4]);

  return prv_request_cfm(dev, DBG_MEM_WRITE_REQ, TASK_DBG, req, sizeof(req), nullptr, 0U);
}

static int prv_start_app(const struct pbl_wifi_aic8800 *dev, uint32_t addr, uint32_t type) {
  uint8_t req[8];

  pbl_put_le32(addr, &req[0]);
  pbl_put_le32(type, &req[4]);

  if (type == BOOT_REBOOT) {
    return prv_send_msg(dev, DBG_START_APP_REQ, TASK_DBG, req, sizeof(req));
  }

  return prv_request_cfm(dev, DBG_START_APP_REQ, TASK_DBG, req, sizeof(req), nullptr, 0U);
}

static int prv_download(const struct pbl_wifi_aic8800 *dev, const uint8_t *fw, size_t size) {
  static uint8_t req[8U + FW_CHUNK];
  int ret;

  for (size_t off = 0U; off < size; off += FW_CHUNK) {
    size_t chunk = PBL_MIN(size - off, (size_t)FW_CHUNK);

    pbl_put_le32(FW_ADDR + off, &req[0]);
    pbl_put_le32(chunk, &req[4]);
    memcpy(&req[8], &fw[off], chunk);

    ret = prv_request_cfm(dev, DBG_MEM_BLOCK_WRITE_REQ, TASK_DBG, req, 8U + chunk, nullptr, 0U);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

// Tell the firmware which of its built-in fixes to apply
static int prv_patch_config(const struct pbl_wifi_aic8800 *dev) {
  uint32_t config;
  uint32_t patch;
  int ret;

  ret = prv_mem_read(dev, FW_ADDR + FW_PATCH_PTR, &config, MSG_TIMEOUT_MS);
  if (ret != 0) {
    return ret;
  }

  ret = prv_mem_read(dev, FW_ADDR + FW_PATCH_PTR + 8U, &patch, MSG_TIMEOUT_MS);
  if (ret != 0) {
    return ret;
  }

  const uint32_t writes[][2] = {
    {patch + 0U, FW_PATCH_MAGIC1},
    {patch + 8U, FW_PATCH_MAGIC2},
    {patch + 4U, FW_PATCH_PAIRS},
    {patch + 12U, 1U},
    {FW_PATCH_PAIRS, config + FW_PATCH_BAND},
    {FW_PATCH_PAIRS + 4U, FW_PATCH_BAND_5G},
    {patch + 48U, 0U},
    {patch + 52U, 0U},
    {patch + 56U, 0U},
    {patch + 60U, 0U},
  };

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(writes); i++) {
    ret = prv_mem_write(dev, writes[i][0], writes[i][1]);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

static int prv_boot(const struct pbl_wifi_aic8800 *dev, uint32_t id) {
  const uint8_t *fw = nullptr;
  size_t size = 0U;
  uint8_t rev;
  int ret;

  rev = (uint8_t)(id >> 16);
  PBL_LOG_DBG("chip id %08lx", (unsigned long)id);

  if ((rev & CHIP_REV_MASK) != CHIP_REV_U02 && (rev & CHIP_REV_MASK) != CHIP_REV_U03) {
    PBL_LOG_ERR("unsupported revision %02x", rev);
    return -ENOTSUP;
  }

  if ((rev & CHIP_H_MASK) == CHIP_H_MASK) {
#if defined(CONFIG_WIFI_AIC8800_FW_H)
    fw = s_fw_h;
    size = sizeof(s_fw_h);
#endif
  } else {
#if defined(CONFIG_WIFI_AIC8800_FW)
    fw = s_fw;
    size = sizeof(s_fw);
#endif
  }

  if (fw == nullptr) {
    PBL_LOG_ERR("no firmware for revision %02x", rev);
    return -ENOTSUP;
  }

  ret = prv_download(dev, fw, size);
  if (ret != 0) {
    return ret;
  }

  ret = prv_patch_config(dev);
  if (ret != 0) {
    return ret;
  }

  return prv_start_app(dev, FW_ADDR, BOOT_AUTO);
}

static void prv_put_chan(uint8_t *chan, const struct pbl_wifi_chan *c, uint8_t flags) {
  pbl_put_le16(c->freq_mhz, &chan[0]);
  chan[2] = (c->freq_mhz >= BASE_5G_MHZ) ? BAND_5G : BAND_2G4;
  chan[3] = (c->passive ? CHAN_NO_IR : 0U) | flags;
  chan[4] = c->power_dbm;
}

// The channels the country allows, those of the 2.4 GHz band first, and how many of each band
static size_t prv_put_chans(const struct pbl_wifi_aic8800 *dev, uint8_t *chans_2g4,
                            uint8_t *chans_5g, size_t *num_5g) {
  struct pbl_wifi_chan chans[PBL_WIFI_CHANS_MAX];
  size_t num = pbl_wifi_get_channels(&dev->wifi, chans);
  size_t num_2g4 = 0U;

  *num_5g = 0U;
  for (size_t i = 0U; i < num; i++) {
    if (chans[i].freq_mhz < BASE_5G_MHZ && num_2g4 < CHAN_2G4_MAX) {
      prv_put_chan(&chans_2g4[num_2g4++ * CHAN_DEF_LEN], &chans[i], 0U);
    } else if (chans[i].freq_mhz >= BASE_5G_MHZ && *num_5g < CHAN_5G_MAX) {
      prv_put_chan(&chans_5g[(*num_5g)++ * CHAN_DEF_LEN], &chans[i], 0U);
    }
  }

  return num_2g4;
}

static int prv_chan_config(const struct pbl_wifi_aic8800 *dev) {
  static uint8_t req[254];
  size_t num_2g4;
  size_t num_5g;

  memset(req, 0, sizeof(req));
  num_2g4 = prv_put_chans(dev, &req[0], &req[CHAN_2G4_MAX * CHAN_DEF_LEN], &num_5g);
  req[252] = (uint8_t)num_2g4;
  req[253] = (uint8_t)num_5g;

  return prv_request_cfm(dev, ME_CHAN_CONFIG_REQ, TASK_ME, req, sizeof(req), nullptr, 0U);
}

static int prv_configure(const struct pbl_wifi_aic8800 *dev) {
  struct pbl_wifi_aic8800_state *s = dev->state;
  static uint8_t req[256];
  uint8_t cfm[28];
  int ret;

  memset(req, 0, sizeof(req));
  req[0] = 1U;
  req[2] = 0x20U;
  ret = prv_request_cfm(dev, MM_SET_STACK_START_REQ, TASK_MM, req, 4U, nullptr, 0U);
  if (ret != 0) {
    return ret;
  }

  req[0] = 1U;
  memcpy(&req[1], s_txpwr, sizeof(s_txpwr));
  ret = prv_request_cfm(dev, MM_SET_TXPWR_LVL_REQ, TASK_MM, req, 1U + sizeof(s_txpwr), nullptr, 0U);
  if (ret != 0) {
    return ret;
  }

  memset(req, 0, sizeof(req));
  pbl_put_le32(0x0f8fU, &req[0]);
  pbl_put_le32(0x0f0fU, &req[4]);
  pbl_put_le32(0x0c34c008U, &req[8]);
  pbl_put_le32(0x264203U, &req[16]);
  ret = prv_request_cfm(dev, MM_SET_RF_CALIB_REQ, TASK_MM, req, 24U, nullptr, 0U);
  if (ret != 0) {
    return ret;
  }

  memset(req, 0, sizeof(req));
  pbl_put_le32(1U, &req[0]);
  ret = prv_request_cfm(dev, MM_GET_MAC_ADDR_REQ, TASK_MM, req, 4U, s->addr, sizeof(s->addr));
  if (ret != 0) {
    return ret;
  }
  if (s->user_addr_set) {
    memcpy(s->addr, s->user_addr, sizeof(s->addr));
  }

  ret = prv_request_cfm(dev, MM_RESET_REQ, TASK_MM, nullptr, 0U, nullptr, 0U);
  if (ret != 0) {
    return ret;
  }

  ret = prv_request_cfm(dev, MM_VERSION_REQ, TASK_MM, nullptr, 0U, cfm, sizeof(cfm));
  if (ret != 0) {
    return ret;
  }
  PBL_LOG_DBG("firmware %08lx", (unsigned long)pbl_get_le32(&cfm[0]));

  // HT on 20 and 40 MHz channels: LDPC, short guard intervals, one stream
  memset(req, 0, sizeof(req));
  pbl_put_le16(HT_CAP_LDPC | HT_CAP_40MHZ | HT_CAP_SGI_20 | HT_CAP_SGI_40, &req[0]);
  req[2] = 0x17U;
  req[3] = 0xffU;
  req[102] = PHY_BW_40MHZ;
  req[103] = 1U;
  // HE on 20 MHz channels, one stream up to MCS 11: MAC, PHY, rates, packet extension
  memcpy(&req[44], s_he_mac, sizeof(s_he_mac));
  memcpy(&req[50], s_he_phy, sizeof(s_he_phy));
  pbl_put_le16(0xfffaU, &req[62]);
  pbl_put_le16(0xfffaU, &req[64]);
  memset(&req[66], 0xff, 8U);
  memcpy(&req[74], s_he_ppe, sizeof(s_he_ppe));
  req[105] = 1U;
  // Power save, which the low power level then turns on
  req[107] = 1U;
  ret = prv_request_cfm(dev, ME_CONFIG_REQ, TASK_ME, req, 112U, nullptr, 0U);
  if (ret != 0) {
    return ret;
  }

  ret = prv_chan_config(dev);
  if (ret != 0) {
    return ret;
  }

  memset(req, 0, sizeof(req));
  pbl_put_le32(300U, &req[64]);
  pbl_put_le16(20U, &req[68]);
  ret = prv_request_cfm(dev, MM_START_REQ, TASK_MM, req, 72U, nullptr, 0U);
  if (ret != 0) {
    return ret;
  }

  // No low power, with its filter disabled
  req[0] = 0U;
  req[1] = 1U;
  ret = prv_request_cfm(dev, ME_SET_LP_LEVEL_REQ, TASK_ME, req, 2U, nullptr, 0U);
  if (ret != 0) {
    return ret;
  }

  memset(req, 0, sizeof(req));
  req[0] = VIF_STA;
  memcpy(&req[2], s->addr, sizeof(s->addr));
  ret = prv_request_cfm(dev, MM_ADD_IF_REQ, TASK_MM, req, 10U, cfm, 2U);
  if (ret != 0) {
    return ret;
  }
  if (cfm[0] != 0U) {
    return -EIO;
  }
  s->vif = cfm[1];

  return 0;
}

static void prv_fifo_copy_in(const struct pbl_wifi_aic8800 *dev, const uint8_t *data, size_t len) {
  struct pbl_wifi_aic8800_state *s = dev->state;
  size_t first = PBL_MIN(len, (size_t)CONFIG_WIFI_AIC8800_RX_FIFO_SIZE - s->rx_head);

  memcpy(&dev->fifo[s->rx_head], data, first);
  memcpy(&dev->fifo[0], &data[first], len - first);
  s->rx_head = (uint16_t)((s->rx_head + len) % CONFIG_WIFI_AIC8800_RX_FIFO_SIZE);
  s->rx_used += (uint16_t)len;
}

static void prv_fifo_copy_out(const struct pbl_wifi_aic8800 *dev, uint8_t *data, size_t len) {
  struct pbl_wifi_aic8800_state *s = dev->state;
  size_t first = PBL_MIN(len, (size_t)CONFIG_WIFI_AIC8800_RX_FIFO_SIZE - s->rx_tail);

  if (data != nullptr) {
    memcpy(data, &dev->fifo[s->rx_tail], first);
    memcpy(&data[first], &dev->fifo[0], len - first);
  }
  s->rx_tail = (uint16_t)((s->rx_tail + len) % CONFIG_WIFI_AIC8800_RX_FIFO_SIZE);
  s->rx_used -= (uint16_t)len;
}

// Turn a received 802.11 data frame into an Ethernet one and queue it
static void prv_rx_data(const struct pbl_wifi_aic8800 *dev, const uint8_t *pkt, size_t len) {
  struct pbl_wifi_aic8800_state *s = dev->state;
  const uint8_t *frame = &pkt[RX_INFO_LEN];
  uint32_t flags = pbl_get_le32(&pkt[RX_FLAGS_OFFSET]);
  uint32_t cipher = pbl_get_le32(&pkt[RX_STAT_OFFSET]) & RX_STAT_CIPHER;
  size_t hdr_len = DOT11_HDR_LEN;
  uint8_t hdr[PBL_WIFI_HDR_LEN];
  uint8_t fifo_hdr[FIFO_HDR_LEN];
  const uint8_t *payload;
  size_t payload_len;
  uint16_t fc;

  if ((flags & RX_FLAG_UPLOAD) == 0U || len < hdr_len) {
    return;
  }

  fc = pbl_get_le16(frame);
  if ((flags & RX_FLAG_MPDU) != 0U && PBL_FIELD_GET(FC_TYPE, fc) == FC_TYPE_MGMT) {
    pbl_wifi_report_mgmt(&dev->wifi, frame, len);
    return;
  }

  if ((flags & RX_FLAGS_NOT_MSDU) != 0U) {
    return;
  }

  if (PBL_FIELD_GET(FC_TYPE, fc) != FC_TYPE_DATA || (fc & FC_NULL) != 0U) {
    return;
  }

  if ((fc & FC_QOS) != 0U) {
    hdr_len += DOT11_QOS_LEN;
    if ((fc & FC_ORDER) != 0U) {
      hdr_len += DOT11_HTC_LEN;
    }
  }

  if (cipher == RX_STAT_CCMP || cipher == RX_STAT_TKIP) {
    hdr_len += DOT11_CCMP_LEN;
  } else if (cipher == RX_STAT_WEP) {
    hdr_len += DOT11_WEP_LEN;
  }

  if (len < hdr_len + LLC_LEN || memcmp(&frame[hdr_len], s_llc_snap, sizeof(s_llc_snap)) != 0) {
    return;
  }

  memcpy(&hdr[0], &frame[((fc & FC_TO_DS) != 0U) ? DOT11_ADDR3 : DOT11_ADDR1], PBL_WIFI_ADDR_LEN);
  memcpy(&hdr[PBL_WIFI_ADDR_LEN], &frame[((fc & FC_FROM_DS) != 0U) ? DOT11_ADDR3 : DOT11_ADDR2],
         PBL_WIFI_ADDR_LEN);
  memcpy(&hdr[2U * PBL_WIFI_ADDR_LEN], &frame[hdr_len + sizeof(s_llc_snap)], 2U);

  payload = &frame[hdr_len + LLC_LEN];
  payload_len = len - hdr_len - LLC_LEN;
  if (payload_len > PBL_WIFI_MTU) {
    return;
  }

  pbl_mutex_lock(&s->rx_lock, PBL_FOREVER);

  if (FIFO_HDR_LEN + sizeof(hdr) + payload_len >
      (size_t)CONFIG_WIFI_AIC8800_RX_FIFO_SIZE - s->rx_used) {
    pbl_mutex_unlock(&s->rx_lock);
    PBL_LOG_DBG("received frame dropped");
    return;
  }

  pbl_put_le16((uint16_t)(sizeof(hdr) + payload_len), fifo_hdr);
  prv_fifo_copy_in(dev, fifo_hdr, sizeof(fifo_hdr));
  prv_fifo_copy_in(dev, hdr, sizeof(hdr));
  prv_fifo_copy_in(dev, payload, payload_len);

  pbl_mutex_unlock(&s->rx_lock);

  pbl_wifi_report_rx(&dev->wifi);
}

static void prv_rx_scan_result(const struct pbl_wifi_aic8800 *dev, const uint8_t *param,
                               size_t len) {
  struct pbl_wifi_bss bss;
  const uint8_t *frame;
  size_t frame_len;

  if (len < 12U) {
    return;
  }

  frame = &param[12];
  frame_len = PBL_MIN((size_t)pbl_get_le16(&param[0]), len - 12U);
  if (frame_len < DOT11_HDR_LEN + BEACON_FIXED) {
    return;
  }

  memcpy(bss.bssid, &frame[DOT11_ADDR3], sizeof(bss.bssid));
  bss.freq_mhz = pbl_get_le16(&param[4]);
  bss.rssi_dbm = (int8_t)param[9];
  bss.capability = pbl_get_le16(&frame[DOT11_HDR_LEN + BEACON_CAPA]);
  bss.ies = &frame[DOT11_HDR_LEN + BEACON_FIXED];
  bss.ies_len = frame_len - DOT11_HDR_LEN - BEACON_FIXED;

  pbl_wifi_report_scan_result(&dev->wifi, &bss);
}

static void prv_rx_connect_ind(const struct pbl_wifi_aic8800 *dev, const uint8_t *param,
                               size_t len) {
  struct pbl_wifi_aic8800_state *s = dev->state;
  struct pbl_wifi_connect_result result = {0};
  size_t req_len;
  size_t resp_len;

  if (len < CONNECT_IND_LEN) {
    return;
  }

  result.status = pbl_get_le16(&param[0]);
  if (result.status != 0U) {
    PBL_LOG_DBG("connection refused, status %u", result.status);
    pbl_wifi_report_connected(&dev->wifi, &result);
    return;
  }

  req_len = pbl_get_le16(&param[CONNECT_IND_REQ_LEN]);
  resp_len = pbl_get_le16(&param[CONNECT_IND_RESP_LEN]);
  if (req_len + resp_len > CONNECT_IND_IES_MAX) {
    req_len = 0U;
    resp_len = 0U;
  }

  memcpy(result.bssid, &param[2], sizeof(result.bssid));
  result.freq_mhz = pbl_get_le16(&param[CONNECT_IND_FREQ]);
  result.req_ies = &param[CONNECT_IND_IES];
  result.req_ies_len = req_len;
  result.resp_ies = &param[CONNECT_IND_IES + req_len];
  result.resp_ies_len = resp_len;

  s->ap = param[10];
  s->connected = true;
  pbl_wifi_report_connected(&dev->wifi, &result);
}

static void prv_rx_msg(const struct pbl_wifi_aic8800 *dev, const uint8_t *msg, size_t len) {
  struct pbl_wifi_aic8800_state *s = dev->state;
  const uint8_t *param = &msg[MSG_HDR_LEN + MSG_PATTERN_LEN];
  size_t param_len;
  uint16_t id;

  if (len < MSG_HDR_LEN + MSG_PATTERN_LEN) {
    return;
  }

  id = pbl_get_le16(&msg[0]);
  param_len = PBL_MIN((size_t)pbl_get_le16(&msg[6]), len - MSG_HDR_LEN - MSG_PATTERN_LEN);

  if (id == s->cfm_id) {
    s->cfm_id = 0xffffU;
    if (s->cfm_buf != nullptr) {
      memcpy(s->cfm_buf, param, PBL_MIN(param_len, s->cfm_size));
    }
    s->cfm_len = (int)param_len;
    pbl_sem_give(&s->cfm);
    return;
  }

  switch (id) {
    case SCANU_RESULT_IND:
      prv_rx_scan_result(dev, param, param_len);
      break;
    case SCANU_START_CFM:
      s->scanning = false;
      pbl_wifi_report_scan_done(&dev->wifi, (param_len >= 2U && param[1] == 0U) ? 0 : -EIO);
      break;
    case SM_CONNECT_IND:
      prv_rx_connect_ind(dev, param, param_len);
      break;
    case MM_RSSI_STATUS_IND:
      // Below the threshold, or back above it
      if (param_len >= 3U && s->signal_threshold != 0) {
        pbl_wifi_report_signal(&dev->wifi, param[1] != 0U, (int8_t)param[2]);
      }
      break;
    case SM_EXTERNAL_AUTH_REQUIRED_IND:
      if (param_len >= AUTH_IND_BSSID + PBL_WIFI_ADDR_LEN) {
        pbl_wifi_report_auth_required(&dev->wifi, &param[AUTH_IND_BSSID]);
      }
      break;
    case SM_DISCONNECT_IND:
      if (param_len < 2U) {
        break;
      }
      s->connected = false;
      pbl_wifi_report_disconnected(&dev->wifi, pbl_get_le16(&param[0]));
      break;
    default:
      PBL_LOG_DBG("message %04x ignored", id);
      break;
  }
}

static void prv_rx_parse(const struct pbl_wifi_aic8800 *dev, size_t len) {
  size_t pos = 0U;

  while (pos + BUS_HDR_LEN <= len) {
    const uint8_t *pkt = &dev->rx[pos];
    size_t pkt_len = pbl_get_le16(pkt);
    size_t total;

    if (pkt_len == 0U) {
      break;
    }

    if ((pkt[2] & TYPE_CFG) == 0U) {
      total = PBL_DIV_ROUND_UP(pkt_len + RX_INFO_LEN, 4U) * 4U;
      if (pos + total > len) {
        break;
      }
      prv_rx_data(dev, pkt, pkt_len);
    } else {
      total = PBL_DIV_ROUND_UP(pkt_len + BUS_HDR_LEN, 4U) * 4U;
      if (pos + total > len) {
        break;
      }
      if (pkt[2] == TYPE_MSG) {
        prv_rx_msg(dev, &pkt[MSG_RX_OFFSET], pkt_len);
      }
    }

    pos += total;
  }
}

// Read what the controller has ready. Returns whether there was something.
static bool prv_rx_once(const struct pbl_wifi_aic8800 *dev) {
  struct pbl_wifi_aic8800_state *s = dev->state;
  uint8_t status;
  uint8_t val;
  size_t len;

  if (pbl_sdio_readb(&s->card, SDIO_FN, F1_STATUS, &status) != 0) {
    return false;
  }

  if ((status & STATUS_OTHER) != 0U) {
    if (pbl_sdio_readb(&s->card, SDIO_FN, F1_INTR_PENDING, &val) == 0) {
      (void)pbl_sdio_writeb(&s->card, SDIO_FN, F1_INTR_PENDING, val & (uint8_t)~INTR_PENDING_SOFT);
    }
    status &= STATUS_LEN;
  }

  if (status == 0U) {
    return false;
  }

  if (status == STATUS_BYTEMODE) {
    if (pbl_sdio_readb(&s->card, SDIO_FN, F1_BYTEMODE_LEN, &val) != 0) {
      return false;
    }
    len = (size_t)val * 4U;
  } else {
    len = (size_t)status * SDIO_BLKSZ;
  }

  if (len == 0U || len > (size_t)CONFIG_WIFI_AIC8800_RX_BUF_SIZE) {
    PBL_LOG_ERR("read of %u bytes does not fit", (unsigned int)len);
    return false;
  }

  if (pbl_sdio_read(&s->card, SDIO_FN, F1_RD_FIFO, dev->rx, len, 0U) != 0) {
    return false;
  }

  prv_rx_parse(dev, len);

  return true;
}

// Awake for what it had to say, and allowed to sleep once nothing has moved for a while, again
// and again
static void prv_ps_update(const struct pbl_wifi_aic8800 *dev, bool rx) {
  struct pbl_wifi_aic8800_state *s = dev->state;

  pbl_mutex_lock(&s->tx_lock, PBL_FOREVER);

  if (rx) {
    (void)prv_wake(dev);
  } else if (s->ps && !s->scanning && s->cfm_id == 0xffffU &&
             (uint32_t)pbl_uptime_ms() - s->active_ms >= (s->asleep ? PS_ALLOW_MS : PS_ACTIVE_MS)) {
    s->asleep = pbl_sdio_writeb(&s->card, SDIO_FN, F1_WAKEUP, WAKEUP_ALLOW_SLEEP) == 0;
    s->active_ms = (uint32_t)pbl_uptime_ms();
  }

  pbl_mutex_unlock(&s->tx_lock);
}

// Without a card interrupt the card is asked, more often while it has something to say
static void prv_thread(void *arg) {
  const struct pbl_wifi_aic8800 *dev = arg;
  struct pbl_wifi_aic8800_state *s = dev->state;
  uint32_t poll_ms = POLL_MAX_MS;

  for (;;) {
    pbl_timeout_t timeout = PBL_FOREVER;
    bool kicked;
    bool any = false;

    if (s->poll) {
      timeout = PBL_MSEC(poll_ms);
    } else if (s->ps) {
      timeout = PBL_MSEC(s->asleep ? PS_ALLOW_MS : PS_ACTIVE_MS);
    }
    kicked = pbl_sem_take(&s->event, timeout) == 0;

    if (!s->running) {
      continue;
    }

    if (kicked) {
      pbl_mutex_lock(&s->tx_lock, PBL_FOREVER);
      (void)prv_wake(dev);
      pbl_mutex_unlock(&s->tx_lock);
    }

    // What arrives while the card interrupt is masked raises none: look again once it is not
    do {
      while (prv_rx_once(dev)) {
        any = true;
      }

      pbl_mmc_sdio_irq_ack(dev->host);
    } while (prv_rx_once(dev));

    if (any || kicked) {
      poll_ms = POLL_MIN_MS;
    } else {
      poll_ms = PBL_MIN(poll_ms + 1U, POLL_MAX_MS);
    }

    prv_ps_update(dev, any);
  }
}

static void prv_sdio_irq(const struct pbl_mmc_host *host, void *arg) {
  const struct pbl_wifi_aic8800 *dev = arg;

  pbl_sem_give(&dev->state->event);
}

static void prv_bus_down(const struct pbl_wifi_aic8800 *dev) {
  struct pbl_wifi_aic8800_state *s = dev->state;

  (void)pbl_sdio_writeb(&s->card, SDIO_FN, F1_INTR_ENABLE, 0U);
  (void)pbl_sdio_enable_func_irq(&s->card, SDIO_FN, false);
  s->running = false;
  pbl_sdio_detach(&s->card);
}

static int prv_bus_up(const struct pbl_wifi_aic8800 *dev) {
  struct pbl_wifi_aic8800_state *s = dev->state;
  struct pbl_mmc_caps caps;
  int ret;

  ret = pbl_sdio_attach(dev->host, &s->card, SDIO_CLOCK);
  if (ret != 0) {
    return ret;
  }

  if (s->card.vendor != SDIO_VENDOR) {
    PBL_LOG_ERR("unexpected card %04x:%04x", s->card.vendor, s->card.device);
    pbl_sdio_detach(&s->card);
    return -ENODEV;
  }

  ret = pbl_sdio_enable_func(&s->card, SDIO_FN, 500U);
  if (ret != 0) {
    goto fail;
  }

  ret = pbl_sdio_set_block_size(&s->card, SDIO_FN, SDIO_BLKSZ);
  if (ret != 0) {
    goto fail;
  }

  ret = pbl_sdio_writeb(&s->card, 0U, F0_PAD_CTRL, PAD_CTRL);
  if (ret != 0) {
    goto fail;
  }

  ret = pbl_sdio_writeb(&s->card, SDIO_FN, F1_BYTEMODE_ENABLE, 1U);
  if (ret != 0) {
    goto fail;
  }

  s->ps = false;
  s->asleep = false;
  s->listen_interval = 0U;
  s->scanning = false;
  s->running = true;

  pbl_mmc_get_caps(dev->host, &caps);
  s->poll = (caps.flags & PBL_MMC_CAP_SDIO_IRQ) == 0U;
  if (!s->poll) {
    ret = pbl_mmc_sdio_irq_enable(dev->host, prv_sdio_irq, (void *)dev);
    if (ret != 0) {
      goto fail;
    }

    ret = pbl_sdio_enable_func_irq(&s->card, SDIO_FN, true);
    if (ret != 0) {
      goto fail;
    }
  }

  ret = pbl_sdio_writeb(&s->card, SDIO_FN, F1_INTR_ENABLE, INTR_ALL);
  if (ret != 0) {
    goto fail;
  }

  // Drop what a controller left running had to say
  pbl_sem_give(&s->event);
  pbl_sleep_ms(STALE_RX_MS);

  return 0;

fail:
  prv_bus_down(dev);
  return ret;
}

static int prv_init(const struct pbl_wifi *wifi) {
  const struct pbl_wifi_aic8800 *dev = prv_dev(wifi);
  struct pbl_wifi_aic8800_state *s = dev->state;
  int ret;

  // Off until started
  ret = pbl_gpio_configure(&dev->enable, PBL_GPIO_OUTPUT_INACTIVE);
  if (ret != 0) {
    return ret;
  }

  pbl_sem_init(&s->event, 0U, 1U);
  pbl_sem_init(&s->cfm, 0U, 1U);
  pbl_mutex_init(&s->tx_lock);
  pbl_mutex_init(&s->cmd_lock);
  pbl_mutex_init(&s->rx_lock);
  s->cfm_id = 0xffffU;
  s->running = false;
  s->thread_started = false;

  return 0;
}

static int prv_start(const struct pbl_wifi *wifi) {
  const struct pbl_wifi_aic8800 *dev = prv_dev(wifi);
  struct pbl_wifi_aic8800_state *s = dev->state;
  bool switched = pbl_gpio_is_connected(&dev->enable);
  uint32_t id;
  int ret;

  if (!s->thread_started) {
    struct pbl_thread_attr attr = {
      .name = "aic8800",
      .entry = prv_thread,
      .arg = (void *)dev,
      .prio = CONFIG_WIFI_AIC8800_THREAD_PRIO,
      .privileged = true,
      .stack = dev->stack,
      .stack_size = dev->stack_size,
    };

    ret = pbl_thread_create(&s->thread, &attr);
    if (ret != 0) {
      return ret;
    }
    s->thread_started = true;
  }

  s->connected = false;
  s->signal_threshold = 0;
  s->rx_head = 0U;
  s->rx_tail = 0U;
  s->rx_used = 0U;

  if (switched) {
    (void)pbl_gpio_set(&dev->enable, true);
    pbl_sleep_ms(POWER_ON_MS);
  }

  // Firmware left running, by a controller that is never off, restarts into the boot ROM, as a
  // card to attach again: the boot ROM declines the request
  for (unsigned int i = 0U; i < ATTACH_TRIES; i++) {
    ret = prv_bus_up(dev);
    if (ret != 0) {
      (void)pbl_gpio_set(&dev->enable, false);
      return ret;
    }

    if (!switched) {
      (void)prv_start_app(dev, BOOT_DELAY_MS, BOOT_REBOOT);
      pbl_sleep_ms(REBOOT_MS);
    }

    ret = prv_mem_read(dev, CHIP_ID_ADDR, &id, PROBE_TIMEOUT_MS);
    if (ret == 0) {
      break;
    }

    prv_bus_down(dev);
  }
  if (ret != 0) {
    PBL_LOG_ERR("no answer from the boot ROM (%d)", ret);
    (void)pbl_gpio_set(&dev->enable, false);
    return ret;
  }

  ret = prv_boot(dev, id);
  if (ret != 0) {
    goto fail;
  }

  // The firmware starts with its interrupt sources disabled
  ret = pbl_sdio_writeb(&s->card, SDIO_FN, F1_INTR_ENABLE, INTR_ALL);
  if (ret != 0) {
    goto fail;
  }

  ret = prv_configure(dev);
  if (ret != 0) {
    goto fail;
  }

  return 0;

fail:
  prv_bus_down(dev);
  (void)pbl_gpio_set(&dev->enable, false);
  return ret;
}

static int prv_stop(const struct pbl_wifi *wifi) {
  const struct pbl_wifi_aic8800 *dev = prv_dev(wifi);

  if (!pbl_gpio_is_connected(&dev->enable)) {
    (void)prv_start_app(dev, BOOT_DELAY_MS, BOOT_REBOOT);
    prv_bus_down(dev);
    // Back in the boot ROM for the next start
    pbl_sleep_ms(BOOT_DELAY_MS + REBOOT_MS);
    return 0;
  }

  prv_bus_down(dev);
  (void)pbl_gpio_set(&dev->enable, false);
  pbl_sleep_ms(POWER_OFF_MS);

  return 0;
}

static int prv_get_addr(const struct pbl_wifi *wifi, uint8_t addr[PBL_WIFI_ADDR_LEN]) {
  memcpy(addr, prv_dev(wifi)->state->addr, PBL_WIFI_ADDR_LEN);

  return 0;
}

static bool prv_freq_wanted(const struct pbl_wifi_scan_params *params, uint16_t freq) {
  if (params->freqs_mhz == nullptr) {
    return true;
  }

  for (size_t i = 0U; i < params->num_freqs; i++) {
    if (params->freqs_mhz[i] == freq) {
      return true;
    }
  }

  return false;
}

static int prv_scan(const struct pbl_wifi *wifi, const struct pbl_wifi_scan_params *params) {
  const struct pbl_wifi_aic8800 *dev = prv_dev(wifi);
  static uint8_t req[376];
  struct pbl_wifi_chan chans[PBL_WIFI_CHANS_MAX];
  uint8_t *ssid = &req[SCAN_CHAN * CHAN_DEF_LEN];
  size_t num = pbl_wifi_get_channels(wifi, chans);
  size_t n = 0U;
  int ret;

  if (params->ssid_len > PBL_WIFI_SSID_MAX) {
    return -EINVAL;
  }

  memset(req, 0, sizeof(req));

  for (size_t i = 0U; i < num && n < SCAN_CHAN; i++) {
    if (prv_freq_wanted(params, chans[i].freq_mhz)) {
      prv_put_chan(&req[n++ * CHAN_DEF_LEN], &chans[i], params->passive ? CHAN_NO_IR : 0U);
    }
  }
  if (n == 0U) {
    return -EINVAL;
  }

  // Without a name to ask for, a passive scan sends no probe request at all
  if (!params->passive) {
    if (params->ssid != nullptr) {
      ssid[0] = (uint8_t)params->ssid_len;
      memcpy(&ssid[1], params->ssid, params->ssid_len);
    }
    req[368] = 1U;
  }

  memset(&req[352], 0xff, PBL_WIFI_ADDR_LEN);
  req[366] = dev->state->vif;
  req[367] = (uint8_t)n;

  dev->state->scanning = true;
  ret = prv_request(dev, SCANU_START_REQ, TASK_SCANU, req, sizeof(req), SCANU_START_CFM_ACCEPT,
                    nullptr, 0U);
  if (ret != 0) {
    dev->state->scanning = false;
  }

  return ret;
}

static int prv_connect(const struct pbl_wifi *wifi, const struct pbl_wifi_connect_params *params) {
  const struct pbl_wifi_aic8800 *dev = prv_dev(wifi);
  static uint8_t req[320];
  uint32_t flags = 0U;
  uint8_t cfm[1];
  int ret;

  if (params->ssid_len > PBL_WIFI_SSID_MAX || params->ies_len > CONNECT_IE_MAX) {
    return -EINVAL;
  }

  memset(req, 0, sizeof(req));

  req[0] = (uint8_t)params->ssid_len;
  memcpy(&req[1], params->ssid, params->ssid_len);

  if (params->bssid != nullptr) {
    memcpy(&req[34], params->bssid, PBL_WIFI_ADDR_LEN);
  } else {
    memset(&req[34], 0xff, PBL_WIFI_ADDR_LEN);
  }

  if (params->freq_mhz != 0U) {
    struct pbl_wifi_chan chans[PBL_WIFI_CHANS_MAX];
    size_t num = pbl_wifi_get_channels(wifi, chans);
    size_t i;

    for (i = 0U; i < num && chans[i].freq_mhz != params->freq_mhz; i++) {
    }
    if (i == num) {
      return -EINVAL;
    }
    prv_put_chan(&req[40], &chans[i], 0U);
  } else {
    pbl_put_le16(0xffffU, &req[40]);
  }

  if (params->pairwise != PBL_WIFI_CIPHER_NONE) {
    flags |= CONNECT_PORT_HOST | CONNECT_PORT_NO_ENC | CONNECT_WPA;
  }
  if (params->pairwise == PBL_WIFI_CIPHER_TKIP) {
    flags |= CONNECT_DISABLE_HT;
  }
  if (params->mfp) {
    flags |= CONNECT_MFP;
  }
  // To another access point of the network, which the firmware moves to
  if (dev->state->connected) {
    flags |= CONNECT_REASSOC;
  }
  pbl_put_le32(flags, &req[48]);
  pbl_put_be16(ETHERTYPE_EAPOL, &req[52]);
  pbl_put_le16((uint16_t)params->ies_len, &req[54]);
  // Awake every that many beacons, and then not for the broadcast traffic of the others
  pbl_put_le16(dev->state->listen_interval, &req[56]);
  req[58] = (dev->state->listen_interval != 0U) ? 1U : 0U;
  req[59] = (params->auth == PBL_WIFI_AUTH_SAE) ? 3U : 0U;
  req[61] = dev->state->vif;
  if (params->ies_len > 0U) {
    memcpy(&req[64], params->ies, params->ies_len);
  }

  ret = prv_request_cfm(dev, SM_CONNECT_REQ, TASK_SM, req, sizeof(req), cfm, sizeof(cfm));
  if (ret != 0) {
    return ret;
  }

  return (cfm[0] == 0U) ? 0 : -EIO;
}

static int prv_disconnect(const struct pbl_wifi *wifi, uint16_t reason) {
  const struct pbl_wifi_aic8800 *dev = prv_dev(wifi);
  uint8_t req[4] = {0};

  pbl_put_le16(reason, &req[0]);
  req[2] = dev->state->vif;

  return prv_request_cfm(dev, SM_DISCONNECT_REQ, TASK_SM, req, sizeof(req), nullptr, 0U);
}

static int prv_send_mgmt(const struct pbl_wifi *wifi, const uint8_t *frame, size_t len) {
  const struct pbl_wifi_aic8800 *dev = prv_dev(wifi);
  struct pbl_wifi_aic8800_state *s = dev->state;
  uint8_t *desc = &dev->tx[BUS_HDR_LEN];
  int ret;

  if (len > MGMT_MAX) {
    return -EMSGSIZE;
  }

  pbl_mutex_lock(&s->tx_lock, PBL_FOREVER);

  memset(desc, 0, HOSTDESC_LEN);
  pbl_put_le16((uint16_t)len, &desc[0]);
  desc[22] = AC_VO;
  desc[23] = TID_NONE;
  desc[24] = s->vif;
  desc[25] = STA_ANY;
  pbl_put_le16(TXU_MGMT, &desc[26]);
  memcpy(&desc[HOSTDESC_LEN], frame, len);

  ret = prv_bus_write(dev, TYPE_DATA_TX, BUS_HDR_LEN + HOSTDESC_LEN + len, CREDIT_DATA_MIN);

  pbl_mutex_unlock(&s->tx_lock);

  return ret;
}

static int prv_auth_done(const struct pbl_wifi *wifi, uint16_t status) {
  const struct pbl_wifi_aic8800 *dev = prv_dev(wifi);
  uint8_t req[4] = {dev->state->vif};

  pbl_put_le16(status, &req[2]);

  // Answered by no confirmation
  return prv_send_msg(dev, SM_EXTERNAL_AUTH_REQUIRED_RSP, TASK_SM, req, sizeof(req));
}

static int prv_add_key(const struct pbl_wifi *wifi, const struct pbl_wifi_key *key) {
  static const uint8_t ciphers[] = {
    [PBL_WIFI_CIPHER_TKIP] = 1U,
    [PBL_WIFI_CIPHER_CCMP] = 2U,
    [PBL_WIFI_CIPHER_BIP_CMAC] = 5U,
  };
  const struct pbl_wifi_aic8800 *dev = prv_dev(wifi);
  struct pbl_wifi_aic8800_state *s = dev->state;
  uint8_t req[44] = {0};
  uint8_t cfm[2];
  int ret;

  if (key->cipher == PBL_WIFI_CIPHER_NONE || key->key_len > PBL_WIFI_KEY_MAX) {
    return -EINVAL;
  }

  req[0] = key->idx;
  req[1] = key->pairwise ? s->ap : STA_ANY;
  req[4] = (uint8_t)key->key_len;
  memcpy(&req[8], key->key, key->key_len);
  req[40] = ciphers[key->cipher];
  req[41] = s->vif;
  req[43] = key->pairwise ? 1U : 0U;

  ret = prv_request_cfm(dev, MM_KEY_ADD_REQ, TASK_MM, req, sizeof(req), cfm, sizeof(cfm));
  if (ret != 0) {
    return ret;
  }

  return (cfm[0] == 0U) ? 0 : -EIO;
}

static int prv_set_port(const struct pbl_wifi *wifi, bool open) {
  const struct pbl_wifi_aic8800 *dev = prv_dev(wifi);
  uint8_t req[2] = {dev->state->ap, open ? 1U : 0U};

  return prv_request_cfm(dev, ME_SET_CONTROL_PORT_REQ, TASK_ME, req, sizeof(req), nullptr, 0U);
}

static int prv_send(const struct pbl_wifi *wifi, const struct pbl_wifi_buf *bufs, size_t num_bufs,
                    size_t len) {
  const struct pbl_wifi_aic8800 *dev = prv_dev(wifi);
  struct pbl_wifi_aic8800_state *s = dev->state;
  // The payload goes after the descriptor, which the Ethernet header is turned into
  uint8_t *frame = &dev->tx[BUS_HDR_LEN + HOSTDESC_LEN - PBL_WIFI_HDR_LEN];
  uint8_t *desc = &dev->tx[BUS_HDR_LEN];
  uint8_t hdr[PBL_WIFI_HDR_LEN];
  size_t pos = 0U;
  int ret;

  if (!s->connected) {
    return -ENOTCONN;
  }

  pbl_mutex_lock(&s->tx_lock, PBL_FOREVER);

  for (size_t i = 0U; i < num_bufs; i++) {
    memcpy(&frame[pos], bufs[i].data, bufs[i].len);
    pos += bufs[i].len;
  }
  memcpy(hdr, frame, sizeof(hdr));

  memset(desc, 0, HOSTDESC_LEN);
  pbl_put_le16((uint16_t)(len - PBL_WIFI_HDR_LEN), &desc[0]);
  memcpy(&desc[8], hdr, sizeof(hdr));
  desc[22] = AC_BE;
  desc[24] = s->vif;
  desc[25] = s->ap;

  ret = prv_bus_write(dev, TYPE_DATA_TX, BUS_HDR_LEN + HOSTDESC_LEN + len - PBL_WIFI_HDR_LEN,
                      CREDIT_DATA_MIN);

  pbl_mutex_unlock(&s->tx_lock);

  return ret;
}

static int prv_recv(const struct pbl_wifi *wifi, void *buf, size_t len) {
  const struct pbl_wifi_aic8800 *dev = prv_dev(wifi);
  struct pbl_wifi_aic8800_state *s = dev->state;
  uint8_t fifo_hdr[FIFO_HDR_LEN];
  size_t frame_len;
  int ret;

  pbl_mutex_lock(&s->rx_lock, PBL_FOREVER);

  if (s->rx_used == 0U) {
    pbl_mutex_unlock(&s->rx_lock);
    return -EAGAIN;
  }

  prv_fifo_copy_out(dev, fifo_hdr, sizeof(fifo_hdr));
  frame_len = pbl_get_le16(fifo_hdr);

  if (frame_len > len) {
    prv_fifo_copy_out(dev, nullptr, frame_len);
    ret = -EMSGSIZE;
  } else {
    prv_fifo_copy_out(dev, buf, frame_len);
    ret = (int)frame_len;
  }

  pbl_mutex_unlock(&s->rx_lock);

  return ret;
}

static int prv_set_power_save(const struct pbl_wifi *wifi, bool enable) {
  const struct pbl_wifi_aic8800 *dev = prv_dev(wifi);
  struct pbl_wifi_aic8800_state *s = dev->state;
  // The level, and no filter on what is received
  uint8_t req[2] = {enable ? 1U : 0U, 1U};
  int ret;

  if (!enable) {
    s->ps = false;
  }

  ret = prv_request_cfm(dev, ME_SET_LP_LEVEL_REQ, TASK_ME, req, sizeof(req), nullptr, 0U);
  if (ret != 0) {
    return ret;
  }

  if (enable) {
    s->ps = true;
    pbl_sem_give(&s->event);
  }

  return 0;
}

static int prv_set_listen_interval(const struct pbl_wifi *wifi, uint16_t beacons) {
  struct pbl_wifi_aic8800_state *s = prv_dev(wifi)->state;

  if (s->connected) {
    return -EBUSY;
  }

  s->listen_interval = beacons;

  return 0;
}

static int prv_set_addr(const struct pbl_wifi *wifi, const uint8_t *addr) {
  struct pbl_wifi_aic8800_state *s = prv_dev(wifi)->state;

  s->user_addr_set = addr != nullptr;
  if (addr != nullptr) {
    memcpy(s->user_addr, addr, sizeof(s->user_addr));
  }

  return 0;
}

static int prv_set_signal_threshold(const struct pbl_wifi *wifi, int8_t dbm,
                                    uint8_t hysteresis_db) {
  const struct pbl_wifi_aic8800 *dev = prv_dev(wifi);
  const uint8_t req[3] = {dev->state->vif, (uint8_t)dbm, hysteresis_db};

  dev->state->signal_threshold = dbm;

  return prv_request(dev, MM_CFG_RSSI_REQ, TASK_MM, req, sizeof(req), MM_CFG_RSSI_CFM, nullptr, 0U);
}

static int prv_update_channels(const struct pbl_wifi *wifi) {
  return prv_chan_config(prv_dev(wifi));
}

// The rate frames are sent at, in kbit/s, from the rate control word of the firmware
static uint32_t prv_rate_kbps(uint32_t rate) {
  const uint32_t mcs = PBL_FIELD_GET(RATE_MCS, rate);
  uint32_t kbps;

  switch (PBL_FIELD_GET(RATE_FORMAT, rate)) {
    case 0U:
    case 1U:
      return (mcs < PBL_ARRAY_SIZE(s_rates_legacy)) ? s_rates_legacy[mcs] * 100U : 0U;
    case 2U:
    case FORMAT_HT_GF:
      if ((mcs & 0x7U) >= PBL_ARRAY_SIZE(s_rates_ht)) {
        return 0U;
      }
      kbps = s_rates_ht[mcs & 0x7U] * 100U;
      // 108 data subcarriers instead of 52
      if (PBL_FIELD_GET(RATE_BW, rate) == PHY_BW_40MHZ) {
        kbps = kbps * 27U / 13U;
      }
      // The short guard interval sends a tenth more
      return (PBL_FIELD_GET(RATE_GI, rate) != 0U) ? kbps * 10U / 9U : kbps;
    case FORMAT_VHT:
      return ((mcs & 0xfU) < PBL_ARRAY_SIZE(s_rates_ht)) ? s_rates_ht[mcs & 0xfU] * 100U : 0U;
    default:
      return ((mcs & 0xfU) < PBL_ARRAY_SIZE(s_rates_he)) ? s_rates_he[mcs & 0xfU] * 100U : 0U;
  }
}

static int prv_get_link(const struct pbl_wifi *wifi, struct pbl_wifi_link *link) {
  const struct pbl_wifi_aic8800 *dev = prv_dev(wifi);
  uint8_t req[2] = {dev->state->ap, 0U};
  uint8_t cfm[9];
  int ret;

  if (!dev->state->connected) {
    return -ENOTCONN;
  }

  ret = prv_request_cfm(dev, MM_GET_STA_INFO_REQ, TASK_MM, req, sizeof(req), cfm, sizeof(cfm));
  if (ret != 0) {
    return ret;
  }

  link->rssi_dbm = (int8_t)cfm[8];
  link->tx_rate_kbps = prv_rate_kbps(pbl_get_le32(&cfm[0]));

  return 0;
}

const struct pbl_wifi_ops pbl_wifi_aic8800_ops = {
  .init = prv_init,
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
  .set_listen_interval = prv_set_listen_interval,
  .set_signal_threshold = prv_set_signal_threshold,
  .get_link = prv_get_link,
};

#include PBL_DT_INSTANCES(aicsemi_aic8800d80)
