/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/bt_hci/ti_cc256x.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_bt_hci_ti_cc256x, CONFIG_DRIVER_BT_HCI_LOG_LEVEL);

#define INIT_SPEED 115200U

#define SHUTDOWN_MS     5U
#define CMD_TIMEOUT_MS  1000U
#define WAKE_TIMEOUT_MS 100U
#define WAKE_ATTEMPTS   3U

// HCILL packets, sent instead of an H4 packet type
#define LL_GO_TO_SLEEP_IND 0x30U
#define LL_GO_TO_SLEEP_ACK 0x31U
#define LL_WAKE_UP_IND     0x32U
#define LL_WAKE_UP_ACK     0x33U

enum ll_state {
  LL_AWAKE,
  LL_SLEEP_PENDING,
  LL_ASLEEP,
  LL_WAKING,
};

#define EVT_CMD_COMPLETE 0x0EU
#define EVT_CMD_STATUS   0x0FU

#define OP_READ_LOCAL_VERSION      0x1001U
#define OP_VS_UPDATE_UART_BAUDRATE 0xFF36U

// Init script: a header, then actions of a type and a size
#define BTS_MAGIC           0x42535442U
#define BTS_HDR_SIZE        32U
#define BTS_ACTION_HDR_SIZE 4U
#define BTS_SEND_COMMAND    1U
#define BTS_DELAY           4U

// The init script of the CC2564B, the only controller the driver loads for now
#define INIT_SCRIPT_NAME "TIInit_6.7.16.bts"

static const uint8_t s_init_script[] = {
#embed INIT_SCRIPT_NAME
};

static const struct pbl_bt_hci_ti_cc256x *prv_get(const struct pbl_bt_hci *hci) {
  return PBL_CONTAINER_OF(hci, const struct pbl_bt_hci_ti_cc256x, hci);
}

static int prv_write(const struct pbl_bt_hci_ti_cc256x *cc, const void *data, size_t len) {
  int ret = pbl_uart_write(cc->uart, data, len, PBL_FOREVER);

  return (ret < 0) ? ret : 0;
}

static int prv_write_byte(const struct pbl_bt_hci_ti_cc256x *cc, uint8_t byte) {
  return prv_write(cc, &byte, 1U);
}

static void prv_ll_rx(const struct pbl_bt_hci_ti_cc256x *cc, uint8_t pkt) {
  struct pbl_bt_hci_ti_cc256x_state *state = cc->state;

  switch (pkt) {
    case LL_GO_TO_SLEEP_IND:
      // Acknowledged whatever the host thought: a wake in progress starts again once it sleeps
      state->ll_state = LL_SLEEP_PENDING;
      (void)pbl_work_submit(&pbl_sys_workq_high, &state->ll_work);
      break;
    case LL_WAKE_UP_IND:
      // Both may wake at once: the indication acknowledges the host's, and is acknowledged
      if (state->ll_state == LL_WAKING) {
        pbl_sem_give(&state->woken);
      }
      state->ll_state = LL_AWAKE;
      state->ll_ack = true;
      (void)pbl_work_submit(&pbl_sys_workq_high, &state->ll_work);
      break;
    case LL_WAKE_UP_ACK:
      if (state->ll_state == LL_WAKING) {
        state->ll_state = LL_AWAKE;
        pbl_sem_give(&state->woken);
      }
      break;
    default:
      break;
  }
}

// Answers what the controller asked for, with the transmit lock held; true if it let it sleep
static bool prv_ll_answer(const struct pbl_bt_hci_ti_cc256x *cc) {
  struct pbl_bt_hci_ti_cc256x_state *state = cc->state;
  bool sleep = false;
  bool ack;

  pbl_irq_lock();
  if (state->ll_state == LL_SLEEP_PENDING) {
    state->ll_state = LL_ASLEEP;
    sleep = true;
  }
  ack = state->ll_ack;
  state->ll_ack = false;
  pbl_irq_unlock();

  if (sleep) {
    (void)prv_write_byte(cc, LL_GO_TO_SLEEP_ACK);
  }
  if (ack) {
    (void)prv_write_byte(cc, LL_WAKE_UP_ACK);
  }

  return sleep && !ack;
}

// The UART receives again, with RTS asserted, so the controller can send
static int prv_ll_resume(const struct pbl_bt_hci_ti_cc256x *cc) {
  int ret;

  if (!cc->state->suspended) {
    return 0;
  }

  ret = pbl_uart_rx_resume(cc->uart);
  if (ret == 0) {
    cc->state->suspended = false;
  }

  return ret;
}

static void prv_ll_wake_cb(const struct pbl_uart *uart, void *arg) {
  const struct pbl_bt_hci_ti_cc256x *cc = arg;

  cc->state->ll_woken = true;
  (void)pbl_work_submit(&pbl_sys_workq_high, &cc->state->ll_work);
}

// While the controller sleeps, the UART stops and the controller signals on CTS to send
static void prv_ll_suspend(const struct pbl_bt_hci_ti_cc256x *cc) {
  struct pbl_bt_hci_ti_cc256x_state *state = cc->state;

  if (state->suspended || state->ll_state != LL_ASLEEP) {
    return;
  }

  state->ll_woken = false;
  if (pbl_uart_rx_suspend(cc->uart, prv_ll_wake_cb, (void *)cc) == 0) {
    state->suspended = true;
  }
}

static int prv_ll_wake(const struct pbl_bt_hci_ti_cc256x *cc) {
  struct pbl_bt_hci_ti_cc256x_state *state = cc->state;
  int ret;

  ret = prv_ll_resume(cc);
  if (ret != 0) {
    return ret;
  }

  for (uint32_t i = 0U; i < WAKE_ATTEMPTS; i++) {
    (void)prv_ll_answer(cc);
    pbl_irq_lock();
    if (state->ll_state != LL_ASLEEP && state->ll_state != LL_WAKING) {
      pbl_irq_unlock();
      return 0;
    }
    state->ll_state = LL_WAKING;
    pbl_irq_unlock();

    pbl_sem_reset(&state->woken);
    ret = prv_write_byte(cc, LL_WAKE_UP_IND);
    if (ret != 0) {
      return ret;
    }

    if (pbl_sem_take(&state->woken, PBL_MSEC(WAKE_TIMEOUT_MS)) == 0) {
      return 0;
    }
  }

  PBL_LOG_ERR("Controller did not wake");
  pbl_irq_lock();
  if (state->ll_state == LL_WAKING) {
    state->ll_state = LL_ASLEEP;
  }
  pbl_irq_unlock();

  return -ETIMEDOUT;
}

static void prv_packet_start(struct pbl_bt_hci_ti_cc256x_state *state, uint8_t type) {
  state->type = type;
  state->pos = 0U;
  switch (type) {
    case PBL_BT_HCI_H4_EVT:
      state->hdr_len = 2U;
      break;
    case PBL_BT_HCI_H4_SCO:
      state->hdr_len = 3U;
      break;
    default:
      state->hdr_len = 4U;
      break;
  }
}

static uint16_t prv_payload_len(const struct pbl_bt_hci_ti_cc256x_state *state) {
  const uint8_t *hdr = state->hdr;

  switch (state->type) {
    case PBL_BT_HCI_H4_EVT:
      return hdr[1];
    case PBL_BT_HCI_H4_SCO:
      return hdr[2];
    case PBL_BT_HCI_H4_ISO:
      return (uint16_t)(hdr[2] | (hdr[3] << 8)) & 0x3FFFU;
    default:
      return (uint16_t)(hdr[2] | (hdr[3] << 8));
  }
}

// Keeps the completion of the command setup waits for
static void prv_setup_evt(struct pbl_bt_hci_ti_cc256x_state *state) {
  const uint8_t *evt = state->rx_evt;
  uint16_t opcode;

  if (evt[0] == EVT_CMD_COMPLETE) {
    opcode = (uint16_t)(evt[3] | (evt[4] << 8));
  } else if (evt[0] == EVT_CMD_STATUS) {
    opcode = (uint16_t)(evt[4] | (evt[5] << 8));
  } else {
    return;
  }

  if (opcode != 0U && opcode == state->wait_op) {
    state->wait_op = 0U;
    memcpy(state->evt_buf, evt, sizeof(state->evt_buf));
    pbl_sem_give(&state->evt);
  }
}

static void prv_rx(const struct pbl_uart *uart, uint8_t byte, void *arg) {
  const struct pbl_bt_hci_ti_cc256x *cc = arg;
  struct pbl_bt_hci_ti_cc256x_state *state = cc->state;
  bool done = false;

  if (state->type == 0U) {
    switch (byte) {
      case PBL_BT_HCI_H4_ACL:
      case PBL_BT_HCI_H4_SCO:
      case PBL_BT_HCI_H4_EVT:
      case PBL_BT_HCI_H4_ISO:
        prv_packet_start(state, byte);
        break;
      default:
        prv_ll_rx(cc, byte);
        return;
    }
  } else {
    uint8_t at = state->pos;

    if (state->pos < state->hdr_len) {
      state->hdr[state->pos++] = byte;
      if (state->pos == state->hdr_len) {
        state->left = prv_payload_len(state);
        done = (state->left == 0U);
      }
    } else {
      state->pos = (state->pos < UINT8_MAX) ? (uint8_t)(state->pos + 1U) : UINT8_MAX;
      done = (--state->left == 0U);
    }

    if (state->setup && state->type == PBL_BT_HCI_H4_EVT && at < sizeof(state->rx_evt)) {
      state->rx_evt[at] = byte;
    }
  }

  // The UART keeps receiving: a byte not taken is lost
  if (!state->setup) {
    (void)pbl_bt_hci_rx(&cc->hci, &byte, 1U);
  }

  if (done) {
    if (state->setup && state->type == PBL_BT_HCI_H4_EVT) {
      prv_setup_evt(state);
    }
    state->type = 0U;
  }
}

// Sends an H4 command packet and waits for its completion, whose parameters are left in evt_buf
static int prv_cmd_raw(const struct pbl_bt_hci_ti_cc256x *cc, const uint8_t *pkt, size_t len) {
  struct pbl_bt_hci_ti_cc256x_state *state = cc->state;
  uint16_t opcode = (uint16_t)(pkt[1] | (pkt[2] << 8));
  const uint8_t *evt = state->evt_buf;
  int ret;

  pbl_mutex_lock(&cc->hci.state->tx_lock, PBL_FOREVER);
  (void)prv_ll_answer(cc);
  ret = prv_ll_wake(cc);
  if (ret == 0) {
    (void)prv_ll_answer(cc);
    pbl_sem_reset(&state->evt);
    state->wait_op = opcode;
    ret = prv_write(cc, pkt, len);
  }
  pbl_mutex_unlock(&cc->hci.state->tx_lock);
  if (ret != 0) {
    return ret;
  }

  if (pbl_sem_take(&state->evt, PBL_MSEC(CMD_TIMEOUT_MS)) != 0) {
    state->wait_op = 0U;
    PBL_LOG_ERR("Command 0x%04x timed out", opcode);
    return -ETIMEDOUT;
  }

  ret = (evt[0] == EVT_CMD_COMPLETE) ? evt[5] : evt[2];

  if (ret != 0) {
    PBL_LOG_ERR("Command 0x%04x failed (0x%02x)", opcode, (unsigned int)ret);
    return -EIO;
  }

  return 0;
}

static int prv_cmd(const struct pbl_bt_hci_ti_cc256x *cc, uint16_t opcode, const void *params,
                   uint8_t len) {
  uint8_t pkt[4U + 8U];

  if (len > sizeof(pkt) - 4U) {
    return -EINVAL;
  }

  pkt[0] = PBL_BT_HCI_H4_CMD;
  pkt[1] = (uint8_t)opcode;
  pkt[2] = (uint8_t)(opcode >> 8);
  pkt[3] = len;
  memcpy(&pkt[4], params, len);

  return prv_cmd_raw(cc, pkt, 4U + len);
}

static int prv_set_speed(const struct pbl_bt_hci_ti_cc256x *cc) {
  struct pbl_uart_config cfg;
  uint8_t speed[4];
  int ret;

  if (cc->max_speed == INIT_SPEED) {
    return 0;
  }

  speed[0] = (uint8_t)cc->max_speed;
  speed[1] = (uint8_t)(cc->max_speed >> 8);
  speed[2] = (uint8_t)(cc->max_speed >> 16);
  speed[3] = (uint8_t)(cc->max_speed >> 24);
  ret = prv_cmd(cc, OP_VS_UPDATE_UART_BAUDRATE, speed, sizeof(speed));
  if (ret != 0) {
    return ret;
  }

  ret = pbl_uart_config_get(cc->uart, &cfg);
  if (ret != 0) {
    return ret;
  }
  cfg.baudrate = cc->max_speed;

  return pbl_uart_configure(cc->uart, &cfg);
}

static int prv_run_script(const struct pbl_bt_hci_ti_cc256x *cc, const uint8_t *data, size_t len) {
  size_t off = BTS_HDR_SIZE;
  int ret;

  if (len < BTS_HDR_SIZE || (uint32_t)(data[0] | (data[1] << 8) | (data[2] << 16) |
                                       ((uint32_t)data[3] << 24)) != BTS_MAGIC) {
    return -EINVAL;
  }

  while (off + BTS_ACTION_HDR_SIZE <= len) {
    uint16_t type = (uint16_t)(data[off] | (data[off + 1U] << 8));
    uint16_t size = (uint16_t)(data[off + 2U] | (data[off + 3U] << 8));
    const uint8_t *action = &data[off + BTS_ACTION_HDR_SIZE];

    off += BTS_ACTION_HDR_SIZE + size;
    if (off > len) {
      return -EINVAL;
    }

    if (type == BTS_SEND_COMMAND) {
      if (size < 4U || action[0] != PBL_BT_HCI_H4_CMD || size != 4U + action[3]) {
        return -EINVAL;
      }
      // The script moves to its operating speed first; the board gives the speed
      if ((uint16_t)(action[1] | (action[2] << 8)) == OP_VS_UPDATE_UART_BAUDRATE) {
        ret = prv_set_speed(cc);
      } else {
        ret = prv_cmd_raw(cc, action, size);
      }
      if (ret != 0) {
        return ret;
      }
    } else if (type == BTS_DELAY && size >= 4U) {
      pbl_sleep_ms((uint32_t)(action[0] | (action[1] << 8) | (action[2] << 16) |
                              ((uint32_t)action[3] << 24)));
    }
  }

  return 0;
}

static int prv_load(const struct pbl_bt_hci_ti_cc256x *cc) {
  const uint8_t *evt = cc->state->evt_buf;
  char name[32];
  uint16_t subver;
  uint32_t major;
  int ret;

  ret = prv_cmd(cc, OP_READ_LOCAL_VERSION, nullptr, 0U);
  if (ret != 0) {
    return ret;
  }

  // The LMP subversion holds the chip, and the firmware version split in its bits
  subver = (uint16_t)(evt[12] | (evt[13] << 8));
  major = (subver & 0x0380U) >> 7;
  if ((subver & 0x8000U) != 0U) {
    major |= 0x8U;
  }
  (void)snprintf(name, sizeof(name), "TIInit_%u.%u.%u.bts",
                 (unsigned int)((subver & 0x7C00U) >> 10), (unsigned int)major,
                 (unsigned int)(subver & 0x007FU));

  if (strcmp(name, INIT_SCRIPT_NAME) != 0) {
    PBL_LOG_ERR("No init script %s", name);
    return -ENOENT;
  }

  PBL_LOG_DBG("Loading %s", name);

  return prv_run_script(cc, s_init_script, sizeof(s_init_script));
}

static void prv_ll_work(struct pbl_work *work) {
  const struct pbl_bt_hci_ti_cc256x *cc =
      PBL_CONTAINER_OF(work, struct pbl_bt_hci_ti_cc256x_state, ll_work)->cc;

  pbl_mutex_lock(&cc->hci.state->tx_lock, PBL_FOREVER);
  if (cc->state->powered) {
    if (cc->state->ll_woken) {
      cc->state->ll_woken = false;
      (void)prv_ll_resume(cc);
    }
    if (prv_ll_answer(cc)) {
      prv_ll_suspend(cc);
    }
  }
  pbl_mutex_unlock(&cc->hci.state->tx_lock);
}

static int prv_power_off(const struct pbl_bt_hci_ti_cc256x *cc) {
  cc->state->powered = false;
  (void)pbl_work_cancel(&cc->state->ll_work);
  (void)pbl_uart_rx_disable(cc->uart);
  cc->state->suspended = false;
  (void)pbl_gpio_set(&cc->enable, false);

  return pbl_clk_disable(&cc->clk);
}

static int prv_open(const struct pbl_bt_hci *hci) {
  const struct pbl_bt_hci_ti_cc256x *cc = prv_get(hci);
  struct pbl_bt_hci_ti_cc256x_state *state = cc->state;
  const struct pbl_uart_config cfg = {
    .baudrate = INIT_SPEED,
    .flow_ctrl = PBL_UART_FLOW_CTRL_RTS_CTS,
  };
  int ret;

  ret = pbl_clk_enable(&cc->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_uart_configure(cc->uart, &cfg);
  if (ret != 0) {
    (void)pbl_clk_disable(&cc->clk);
    return ret;
  }

  state->type = 0U;
  state->ll_state = LL_AWAKE;
  state->ll_ack = false;
  state->ll_woken = false;
  state->suspended = false;
  state->setup = true;
  state->powered = true;
  ret = pbl_uart_rx_enable(cc->uart, prv_rx, (void *)cc);
  if (ret != 0) {
    (void)prv_power_off(cc);
    return ret;
  }

  (void)pbl_gpio_set(&cc->enable, false);
  pbl_sleep_ms(SHUTDOWN_MS);
  (void)pbl_gpio_set(&cc->enable, true);

  ret = prv_load(cc);
  if (ret != 0) {
    (void)prv_power_off(cc);
    return ret;
  }

  state->setup = false;
  PBL_LOG_DBG("Controller up");

  return 0;
}

static int prv_close(const struct pbl_bt_hci *hci) {
  return prv_power_off(prv_get(hci));
}

static int prv_tx_begin(const struct pbl_bt_hci *hci, uint8_t type, size_t len) {
  const struct pbl_bt_hci_ti_cc256x *cc = prv_get(hci);
  int ret;

  (void)prv_ll_answer(cc);
  ret = prv_ll_wake(cc);
  if (ret != 0) {
    return ret;
  }
  (void)prv_ll_answer(cc);

  return prv_write_byte(cc, type);
}

static int prv_tx_write(const struct pbl_bt_hci *hci, const void *data, size_t len) {
  return prv_write(prv_get(hci), data, len);
}

const struct pbl_bt_hci_ops pbl_bt_hci_ti_cc256x_ops = {
  .open = prv_open,
  .close = prv_close,
  .tx_begin = prv_tx_begin,
  .tx_write = prv_tx_write,
};

int pbl_bt_hci_ti_cc256x_init(const struct pbl_device *dev) {
  const struct pbl_bt_hci_ti_cc256x *cc =
      PBL_CONTAINER_OF(dev, const struct pbl_bt_hci_ti_cc256x, hci.dev);

  int ret;

  cc->state->cc = cc;
  pbl_work_init(&cc->state->ll_work, prv_ll_work);

  ret = pbl_pinctrl_select_state(&cc->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  return pbl_gpio_configure(&cc->enable, PBL_GPIO_OUTPUT_INACTIVE);
}

#include PBL_DT_INSTANCES(ti_cc2560)
