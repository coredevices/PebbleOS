/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/bt_hci/bluenrg.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_bt_hci_bluenrg, CONFIG_DRIVER_BT_HCI_LOG_LEVEL);

#define HDR_SIZE   5U
#define CTRL_WRITE 0x0aU
#define CTRL_READ  0x0bU
#define READY      0x02U

#define RESET_MS        5U
#define BOOT_TIMEOUT_MS 200U
#define TX_TIMEOUT_MS   100U
#define RX_TRIES        100U

#define BD_ADDR_LEN      6U
#define H4_CMD           0x01U
#define H4_EVT           0x04U
#define EVT_CMD_COMPLETE 0x0eU
#define EVT_VENDOR       0xffU

#define HCI_RESET                  0x0c03U
#define ACI_HAL_WRITE_CONFIG_DATA  0xfc0cU
#define ACI_HAL_SET_TX_POWER_LEVEL 0xfc0fU
#define TX_POWER_MINUS_2_DBM       4U
#define CMD_HDR_SIZE               4U
#define VENDOR_PARAMS_MAX          8U
#define CONFIG_PUBADDR             0x00U
#define CONFIG_LL_WITHOUT_HOST     0x2cU

// Read with ones going out
static const uint8_t s_ones[BLUENRG_BUF_SIZE] = {[0 ... BLUENRG_BUF_SIZE - 1U] = 0xffU};

static const struct pbl_bt_hci_bluenrg *prv_get(const struct pbl_bt_hci *hci) {
  return PBL_CONTAINER_OF(hci, const struct pbl_bt_hci_bluenrg, hci);
}

// The header, then the data if the controller is ready for it. Returns the bytes written or read,
// 0 if the controller was not ready, had no room or nothing to give, or a negative errno.
static int prv_exchange(const struct pbl_bt_hci_bluenrg *nrg, uint8_t ctrl, const uint8_t *tx,
                        uint8_t *rx, size_t len) {
  const uint8_t req[HDR_SIZE] = {ctrl, 0U, 0U, 0U, 0U};
  uint8_t hdr[HDR_SIZE];
  struct pbl_spi_xfer xfer = {.tx_buf = req, .rx_buf = hdr, .len = HDR_SIZE};
  size_t n = 0U;
  int ret;

  // The host writes while the controller is read
  pbl_mutex_lock(&nrg->state->lock, PBL_FOREVER);

  ret = pbl_spi_hold(&nrg->spi);
  if (ret != 0) {
    pbl_mutex_unlock(&nrg->state->lock);
    return ret;
  }

  pbl_spi_cs_set(&nrg->spi, true);

  ret = pbl_spi_transfer(&nrg->spi, &xfer, 1U);
  if (ret == 0 && hdr[0] == READY) {
    if (ctrl == CTRL_WRITE) {
      n = hdr[1] >= len ? len : 0U;
      xfer = (struct pbl_spi_xfer){.tx_buf = tx, .len = n};
    } else {
      n = PBL_MIN((size_t)hdr[3] | ((size_t)hdr[4] << 8), len);
      xfer = (struct pbl_spi_xfer){.tx_buf = s_ones, .rx_buf = rx, .len = n};
    }
    if (n > 0U) {
      ret = pbl_spi_transfer(&nrg->spi, &xfer, 1U);
    }
  }

  pbl_spi_release(&nrg->spi);
  pbl_mutex_unlock(&nrg->state->lock);

  return ret != 0 ? ret : (int)n;
}

// The controller is not ready while it wakes up or has no room yet
static int prv_write(const struct pbl_bt_hci_bluenrg *nrg, const uint8_t *buf, size_t len) {
  uint64_t end = pbl_uptime_ms() + TX_TIMEOUT_MS;
  int ret;

  for (;;) {
    ret = prv_exchange(nrg, CTRL_WRITE, buf, nullptr, len);
    if (ret != 0) {
      break;
    }
    if (pbl_uptime_ms() >= end) {
      ret = -ETIMEDOUT;
      break;
    }
    pbl_sleep_ms(1U);
  }

  if (ret < 0) {
    PBL_LOG_ERR("Write of %u bytes failed (%d)", (unsigned int)len, ret);
    return ret;
  }

  return 0;
}

// Waits for the next packet, before the host takes over. The interrupt line is also high while
// the controller starts, with nothing to read.
static int prv_read_sync(const struct pbl_bt_hci_bluenrg *nrg) {
  struct pbl_bt_hci_bluenrg_state *state = nrg->state;
  uint64_t end = pbl_uptime_ms() + BOOT_TIMEOUT_MS;
  int ret;

  for (;;) {
    if (pbl_gpio_get(&nrg->irq_in)) {
      ret = prv_exchange(nrg, CTRL_READ, nullptr, state->rx_buf, sizeof(state->rx_buf));
      if (ret != 0) {
        return ret;
      }
    }
    if (pbl_uptime_ms() >= end) {
      return -ETIMEDOUT;
    }
    pbl_sleep_ms(1U);
  }
}

// Hands over what is held, then reads while the controller has data, until the host stops taking.
// A controller that is waking up keeps the line high with nothing to read yet.
static void prv_rx_work(struct pbl_work *work) {
  struct pbl_bt_hci_bluenrg_state *state =
      PBL_CONTAINER_OF(work, struct pbl_bt_hci_bluenrg_state, rx_work);
  const struct pbl_bt_hci_bluenrg *nrg = state->nrg;
  unsigned int tries = 0U;
  int ret;

  while (state->open) {
    if (state->rx_pos < state->rx_len) {
      state->rx_pos += (uint16_t)pbl_bt_hci_rx(&nrg->hci, &state->rx_buf[state->rx_pos],
                                               state->rx_len - state->rx_pos);
      if (state->rx_pos < state->rx_len) {
        return;
      }
    }

    if (!pbl_gpio_get(&nrg->irq_in)) {
      return;
    }

    ret = prv_exchange(nrg, CTRL_READ, nullptr, state->rx_buf, sizeof(state->rx_buf));
    if (ret <= 0) {
      if (++tries > RX_TRIES) {
        PBL_LOG_ERR("Read failed (%d)", ret);
        return;
      }
      pbl_sleep_ms(1U);
      continue;
    }

    tries = 0U;
    state->rx_pos = 0U;
    state->rx_len = (uint16_t)ret;
  }
}

static void prv_irq_handler(void *arg) {
  const struct pbl_bt_hci_bluenrg *nrg = arg;

  pbl_work_submit(&pbl_sys_workq, &nrg->state->rx_work);
}

// The controller starts with a vendor event telling it is up, which no host expects
static int prv_reset(const struct pbl_bt_hci_bluenrg *nrg) {
  struct pbl_bt_hci_bluenrg_state *state = nrg->state;
  int ret;

  ret = pbl_gpio_set(&nrg->reset, true);
  if (ret != 0) {
    return ret;
  }

  pbl_sleep_ms(RESET_MS);

  ret = pbl_gpio_set(&nrg->reset, false);
  if (ret != 0) {
    return ret;
  }

  ret = prv_read_sync(nrg);
  if (ret < 0) {
    return -ENODEV;
  }

  if (ret < 2 || state->rx_buf[0] != H4_EVT || state->rx_buf[1] != EVT_VENDOR) {
    PBL_LOG_WRN("No start event, %d bytes", ret);
  }

  return 0;
}

// A vendor command, completed before the host takes over
static int prv_vendor_cmd(const struct pbl_bt_hci_bluenrg *nrg, uint16_t opcode,
                          const uint8_t *params, uint8_t len) {
  uint8_t cmd[CMD_HDR_SIZE + VENDOR_PARAMS_MAX] = {H4_CMD, opcode & 0xffU, opcode >> 8, len};
  const uint8_t *evt = nrg->state->rx_buf;
  int ret;

  if (len > VENDOR_PARAMS_MAX) {
    return -EINVAL;
  }

  memcpy(&cmd[CMD_HDR_SIZE], params, len);

  ret = prv_write(nrg, cmd, CMD_HDR_SIZE + len);
  if (ret != 0) {
    return ret;
  }

  ret = prv_read_sync(nrg);
  if (ret < 0) {
    return ret;
  }

  // Event, command complete, length, credits, opcode, status
  if (ret < 7 || evt[0] != H4_EVT || evt[1] != EVT_CMD_COMPLETE || evt[4] != cmd[1] ||
      evt[5] != cmd[2]) {
    return -EIO;
  }

  return evt[6] == 0U ? 0 : -EIO;
}

// The controller alone, without its own host and the placeholder address it reports otherwise,
// so that the host takes a random one. The transmit power is the one the internal low speed
// oscillator keeps connections at.
static int prv_setup(const struct pbl_bt_hci_bluenrg *nrg) {
  static const uint8_t ll_only[] = {CONFIG_LL_WITHOUT_HOST, 1U, 1U};
  static const uint8_t no_addr[2U + BD_ADDR_LEN] = {CONFIG_PUBADDR, BD_ADDR_LEN};
  static const uint8_t tx_power[] = {1U, TX_POWER_MINUS_2_DBM};
  int ret;

  ret = prv_vendor_cmd(nrg, ACI_HAL_WRITE_CONFIG_DATA, ll_only, sizeof(ll_only));
  if (ret != 0) {
    return ret;
  }

  ret = prv_vendor_cmd(nrg, ACI_HAL_WRITE_CONFIG_DATA, no_addr, sizeof(no_addr));
  if (ret != 0) {
    return ret;
  }

  return prv_vendor_cmd(nrg, ACI_HAL_SET_TX_POWER_LEVEL, tx_power, sizeof(tx_power));
}

// Setup is lost when the controller restarts
static int prv_start(const struct pbl_bt_hci_bluenrg *nrg) {
  int ret;

  ret = prv_reset(nrg);
  if (ret == 0) {
    ret = prv_setup(nrg);
  }
  if (ret != 0) {
    PBL_LOG_ERR("Setup failed (%d)", ret);
    (void)pbl_gpio_set(&nrg->reset, true);
  }

  return ret;
}

static int prv_run(const struct pbl_bt_hci_bluenrg *nrg) {
  struct pbl_bt_hci_bluenrg_state *state = nrg->state;
  int ret;

  state->open = true;

  ret = pbl_intc_enable(&nrg->irq);
  if (ret != 0) {
    state->open = false;
    (void)pbl_gpio_set(&nrg->reset, true);
    return ret;
  }

  pbl_work_submit(&pbl_sys_workq, &state->rx_work);

  return 0;
}

static void prv_stop(const struct pbl_bt_hci_bluenrg *nrg) {
  nrg->state->open = false;
  (void)pbl_intc_disable(&nrg->irq);
  (void)pbl_work_cancel_sync(&nrg->state->rx_work);
}

static int prv_open(const struct pbl_bt_hci *hci) {
  const struct pbl_bt_hci_bluenrg *nrg = prv_get(hci);
  int ret;

  ret = prv_start(nrg);
  if (ret != 0) {
    return ret;
  }

  nrg->state->rx_len = 0U;
  nrg->state->rx_pos = 0U;

  return prv_run(nrg);
}

static int prv_close(const struct pbl_bt_hci *hci) {
  const struct pbl_bt_hci_bluenrg *nrg = prv_get(hci);

  prv_stop(nrg);

  return pbl_gpio_set(&nrg->reset, true);
}

static int prv_tx_begin(const struct pbl_bt_hci *hci, uint8_t type, size_t len) {
  struct pbl_bt_hci_bluenrg_state *state = prv_get(hci)->state;

  if (len + 1U > sizeof(state->tx_buf)) {
    return -EMSGSIZE;
  }

  state->tx_buf[0] = type;
  state->tx_len = 1U;

  return 0;
}

static int prv_tx_write(const struct pbl_bt_hci *hci, const void *data, size_t len) {
  struct pbl_bt_hci_bluenrg_state *state = prv_get(hci)->state;

  if (state->tx_len + len > sizeof(state->tx_buf)) {
    return -EMSGSIZE;
  }

  memcpy(&state->tx_buf[state->tx_len], data, len);
  state->tx_len += (uint16_t)len;

  return 0;
}

// The controller restarts on a reset command, losing its setup and the commands that follow before
// it is up: it is restarted and set up here instead, and the command completed for the host
static int prv_hci_reset(const struct pbl_bt_hci_bluenrg *nrg) {
  static const uint8_t complete[] = {
    H4_EVT, EVT_CMD_COMPLETE, 4U, 1U, HCI_RESET & 0xffU, HCI_RESET >> 8, 0U,
  };
  struct pbl_bt_hci_bluenrg_state *state = nrg->state;
  uint64_t end = pbl_uptime_ms() + TX_TIMEOUT_MS;
  int ret;

  prv_stop(nrg);

  // What the host has not taken yet goes first, for its packets to stay whole
  while (state->rx_pos < state->rx_len) {
    state->rx_pos += (uint16_t)pbl_bt_hci_rx(&nrg->hci, &state->rx_buf[state->rx_pos],
                                             state->rx_len - state->rx_pos);
    if (state->rx_pos == state->rx_len) {
      break;
    }
    if (pbl_uptime_ms() >= end) {
      (void)prv_run(nrg);
      return -EBUSY;
    }
    pbl_sleep_ms(1U);
  }

  ret = prv_start(nrg);
  if (ret != 0) {
    return ret;
  }

  memcpy(state->rx_buf, complete, sizeof(complete));
  state->rx_len = sizeof(complete);
  state->rx_pos = 0U;

  return prv_run(nrg);
}

static int prv_tx_end(const struct pbl_bt_hci *hci) {
  const struct pbl_bt_hci_bluenrg *nrg = prv_get(hci);
  struct pbl_bt_hci_bluenrg_state *state = nrg->state;
  static const uint8_t reset[] = {H4_CMD, HCI_RESET & 0xffU, HCI_RESET >> 8, 0U};

  if (state->tx_len == sizeof(reset) && memcmp(state->tx_buf, reset, sizeof(reset)) == 0) {
    return prv_hci_reset(nrg);
  }

  return prv_write(nrg, state->tx_buf, state->tx_len);
}

static void prv_rx_resume(const struct pbl_bt_hci *hci) {
  pbl_work_submit(&pbl_sys_workq, &prv_get(hci)->state->rx_work);
}

const struct pbl_bt_hci_ops pbl_bt_hci_bluenrg_ops = {
  .open = prv_open,
  .close = prv_close,
  .tx_begin = prv_tx_begin,
  .tx_write = prv_tx_write,
  .tx_end = prv_tx_end,
  .rx_resume = prv_rx_resume,
};

int pbl_bt_hci_bluenrg_init(const struct pbl_device *dev) {
  const struct pbl_bt_hci_bluenrg *nrg =
      PBL_CONTAINER_OF(dev, const struct pbl_bt_hci_bluenrg, hci.dev);
  int ret;

  nrg->state->nrg = nrg;
  pbl_mutex_init(&nrg->state->lock);
  pbl_work_init(&nrg->state->rx_work, prv_rx_work);

  ret = pbl_gpio_configure(&nrg->reset, PBL_GPIO_OUTPUT_ACTIVE);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_gpio_configure(&nrg->irq_in, PBL_GPIO_INPUT);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_spi_setup(&nrg->spi);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_intc_request(&nrg->irq, prv_irq_handler, (void *)nrg);
  if (ret != 0) {
    return ret;
  }

  return pbl_intc_disable(&nrg->irq);
}

#include PBL_DT_INSTANCES(st_bluenrg_ms)
