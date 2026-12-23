/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/ethercat/ethercat.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(ethercat, CONFIG_ETHERCAT_LOG_LEVEL);

#define SM_MBX_OUT 0U
#define SM_MBX_IN  1U
#define SM_PD_OUT  2U
#define SM_PD_IN   3U

#define DC_SYNC0_ACTIVE 0x03U

#define MBX_ERR_SYNTAX      0x0001U
#define MBX_ERR_UNSUPPORTED 0x0002U
#define MBX_ERR_INVALID_LEN 0x0008U
#define MBX_ERR_SERVICE     0x0001U

#define WD_STATUS_OK PBL_BIT(0)

/* Bounded, so that a stuck interrupt cannot starve the thread. */
#define EVENT_ROUNDS 8U

PBL_WORKQ_DEFINE(s_workq);
static struct pbl_thread s_thread;
PBL_THREAD_STACK_DEFINE(s_stack, CONFIG_ETHERCAT_THREAD_STACK_SIZE);
static PBL_MUTEX_DEFINE(s_thread_lock);
static bool s_thread_started;

struct prv_sm {
  uint16_t start;
  uint16_t len;
  uint8_t control;
  uint8_t status;
  uint8_t activate;
  uint8_t pdi_control;
};

static int prv_read_sm(struct pbl_ethercat *ec, uint8_t n, struct prv_sm *sm) {
  uint8_t raw[8];
  int ret;

  ret = pbl_esc_read(ec->cfg.esc, PBL_ESC_REG_SM(n), raw, sizeof(raw));
  if (ret != 0) {
    return ret;
  }

  sm->start = pbl_get_le16(&raw[PBL_ESC_SM_START]);
  sm->len = pbl_get_le16(&raw[PBL_ESC_SM_LEN]);
  sm->control = raw[PBL_ESC_SM_CONTROL];
  sm->status = raw[PBL_ESC_SM_STATUS];
  sm->activate = raw[PBL_ESC_SM_ACTIVATE];
  sm->pdi_control = raw[PBL_ESC_SM_PDI_CONTROL];

  return 0;
}

static int prv_set_mask(struct pbl_ethercat *ec, uint32_t mask) {
  uint8_t raw[4];

  ec->mask = mask;
  pbl_put_le32(mask, raw);
  return pbl_esc_write(ec->cfg.esc, PBL_ESC_REG_AL_EVENT_MASK, raw, sizeof(raw));
}

/*
 * The master reading the send mailbox raises the event of SyncManager 1 until the next message is
 * written: it is only enabled while a message waits for the master.
 */
static void prv_mbx_set_busy(struct pbl_ethercat *ec, bool busy) {
  uint32_t mask = ec->mask & ~PBL_ESC_AL_EVENT_SM(SM_MBX_IN);

  ec->mbx_busy = busy;
  if (busy) {
    mask |= PBL_ESC_AL_EVENT_SM(SM_MBX_IN);
  }
  if (mask != ec->mask) {
    (void)prv_set_mask(ec, mask);
  }
}

static int prv_write_status(struct pbl_ethercat *ec) {
  uint8_t status = ec->state | (ec->error ? PBL_ESC_AL_STATE_ERROR : 0U);
  uint8_t code[2];
  int ret;

  pbl_put_le16(ec->error ? ec->error_code : PBL_ETHERCAT_AL_NO_ERROR, code);
  ret = pbl_esc_write(ec->cfg.esc, PBL_ESC_REG_AL_STATUS_CODE, code, sizeof(code));
  if (ret != 0) {
    return ret;
  }

  return pbl_esc_write(ec->cfg.esc, PBL_ESC_REG_AL_STATUS, &status, sizeof(status));
}

static uint16_t prv_notify(struct pbl_ethercat *ec, uint8_t from, uint8_t to) {
  const struct pbl_ethercat_callbacks *cb = ec->cfg.cb;

  if (cb == nullptr || cb->state == nullptr) {
    return PBL_ETHERCAT_AL_NO_ERROR;
  }

  return cb->state(ec, from, to, ec->cfg.arg);
}

/* Mailbox */

static void prv_mbx_flush(struct pbl_ethercat *ec) {
  (void)pbl_mutex_lock(&ec->lock, PBL_FOREVER);
  ec->tx_head = 0U;
  ec->tx_count = 0U;
  pbl_mutex_unlock(&ec->lock);
  ec->mbx_busy = false;
  ec->last.len = 0U;
  ec->rx_cnt = 0U;
  ec->tx_cnt = 0U;
}

static int prv_mbx_write(struct pbl_ethercat *ec, const struct pbl_ethercat__msg *msg) {
  const struct pbl_ethercat_device *dev = ec->cfg.dev;

  memset(ec->mbx, 0, dev->mbx_in_size);
  memcpy(ec->mbx, msg->data, msg->len);
  /* Writing the last byte hands the mailbox over to the master. */
  return pbl_esc_write(ec->cfg.esc, dev->mbx_in_start, ec->mbx, dev->mbx_in_size);
}

/* Write the next queued message, if the master read the last one. */
static void prv_mbx_kick(struct pbl_ethercat *ec) {
  struct pbl_ethercat__msg *msg;
  struct prv_sm sm;

  if (ec->mbx_busy || ec->state < PBL_ESC_AL_STATE_PREOP) {
    return;
  }
  if (prv_read_sm(ec, SM_MBX_IN, &sm) != 0 || (sm.status & PBL_ESC_SM_STATUS_MBX_FULL) != 0U) {
    return;
  }

  (void)pbl_mutex_lock(&ec->lock, PBL_FOREVER);
  if (ec->tx_count == 0U) {
    pbl_mutex_unlock(&ec->lock);
    return;
  }
  msg = &ec->txq[ec->tx_head];
  ec->tx_cnt = (uint8_t)(ec->tx_cnt % 7U + 1U);
  msg->data[5] = (uint8_t)((msg->data[5] & 0x0fU) | (ec->tx_cnt << 4));
  ec->last = *msg;
  ec->tx_head = (uint8_t)((ec->tx_head + 1U) % CONFIG_ETHERCAT_MBX_QUEUE);
  ec->tx_count--;
  pbl_mutex_unlock(&ec->lock);

  if (prv_mbx_write(ec, &ec->last) == 0) {
    prv_mbx_set_busy(ec, true);
  }
}

static int prv_mbx_queue(struct pbl_ethercat *ec, uint8_t type, const uint8_t *hdr, size_t hdr_len,
                         const uint8_t *data, size_t len) {
  struct pbl_ethercat__msg *msg;

  (void)pbl_mutex_lock(&ec->lock, PBL_FOREVER);
  if (ec->tx_count == CONFIG_ETHERCAT_MBX_QUEUE) {
    pbl_mutex_unlock(&ec->lock);
    return -EAGAIN;
  }

  msg = &ec->txq[(ec->tx_head + ec->tx_count) % CONFIG_ETHERCAT_MBX_QUEUE];
  pbl_put_le16((uint16_t)(hdr_len + len), &msg->data[0]);
  pbl_put_le16(0U, &msg->data[2]);
  msg->data[4] = 0U;
  msg->data[5] = type;
  memcpy(&msg->data[PBL_ETHERCAT_MBX_HDR_LEN], hdr, hdr_len);
  if (len > 0U) {
    memcpy(&msg->data[PBL_ETHERCAT_MBX_HDR_LEN + hdr_len], data, len);
  }
  msg->len = (uint16_t)(PBL_ETHERCAT_MBX_HDR_LEN + hdr_len + len);
  ec->tx_count++;
  pbl_mutex_unlock(&ec->lock);

  return 0;
}

static void prv_mbx_error(struct pbl_ethercat *ec, uint16_t code) {
  uint8_t msg[4];

  pbl_put_le16(MBX_ERR_SERVICE, &msg[0]);
  pbl_put_le16(code, &msg[2]);
  (void)prv_mbx_queue(ec, PBL_ETHERCAT_MBX_ERR, msg, sizeof(msg), nullptr, 0U);
}

static void prv_mbx_receive(struct pbl_ethercat *ec) {
  const struct pbl_ethercat_device *dev = ec->cfg.dev;
  uint16_t len;
  uint8_t type;
  uint8_t cnt;

  /* Reading the last byte frees the mailbox for the master. */
  if (pbl_esc_read(ec->cfg.esc, dev->mbx_out_start, ec->mbx, dev->mbx_out_size) != 0) {
    return;
  }
  if (ec->state < PBL_ESC_AL_STATE_PREOP) {
    return;
  }

  len = pbl_get_le16(&ec->mbx[0]);
  type = ec->mbx[5] & 0x0fU;
  cnt = (ec->mbx[5] >> 4) & 0x07U;

  if (len > dev->mbx_out_size - PBL_ETHERCAT_MBX_HDR_LEN) {
    prv_mbx_error(ec, MBX_ERR_INVALID_LEN);
    return;
  }
  if (len == 0U) {
    prv_mbx_error(ec, MBX_ERR_SYNTAX);
    return;
  }
  /* A repeated counter is the master sending the same message again. */
  if (cnt != 0U && cnt == ec->rx_cnt) {
    return;
  }
  ec->rx_cnt = cnt;

  for (size_t i = 0U; i < CONFIG_ETHERCAT_MBX_HANDLERS; i++) {
    const struct pbl_ethercat_mbx_handler *h = ec->handlers[i];

    if (h != nullptr && h->type == type) {
      h->receive(ec, &ec->mbx[PBL_ETHERCAT_MBX_HDR_LEN], len, h->arg);
      return;
    }
  }

  prv_mbx_error(ec, MBX_ERR_UNSUPPORTED);
}

static void prv_mbx_repeat(struct pbl_ethercat *ec) {
  struct prv_sm sm;
  uint8_t pdi_control;

  if (prv_read_sm(ec, SM_MBX_IN, &sm) != 0) {
    return;
  }
  if (((sm.activate ^ sm.pdi_control) & PBL_ESC_SM_ACTIVATE_REPEAT) == 0U) {
    return;
  }

  if (ec->last.len > 0U) {
    (void)prv_mbx_write(ec, &ec->last);
    prv_mbx_set_busy(ec, true);
  }
  pdi_control = (uint8_t)((sm.pdi_control & ~PBL_ESC_SM_PDI_REPEAT_ACK) |
                          (sm.activate & PBL_ESC_SM_ACTIVATE_REPEAT));
  (void)pbl_esc_write(ec->cfg.esc, PBL_ESC_REG_SM(SM_MBX_IN) + PBL_ESC_SM_PDI_CONTROL, &pdi_control,
                      sizeof(pdi_control));
}

/* Process data */

static void prv_cycle(struct pbl_ethercat *ec) {
  const struct pbl_ethercat_callbacks *cb = ec->cfg.cb;
  const struct pbl_ethercat_device *dev = ec->cfg.dev;

  if (ec->state < PBL_ESC_AL_STATE_SAFEOP) {
    return;
  }

  if (ec->out_len > 0U &&
      pbl_esc_read(ec->cfg.esc, dev->pd_out_start, ec->pd_out, ec->out_len) == 0 &&
      ec->state == PBL_ESC_AL_STATE_OP && cb != nullptr && cb->outputs != nullptr) {
    cb->outputs(ec, ec->pd_out, ec->out_len, ec->cfg.arg);
  }

  if (ec->in_len > 0U) {
    if (cb != nullptr && cb->inputs != nullptr) {
      cb->inputs(ec, ec->pd_in, ec->in_len, ec->cfg.arg);
    }
    (void)pbl_esc_write(ec->cfg.esc, dev->pd_in_start, ec->pd_in, ec->in_len);
  }
}

static uint32_t prv_pd_mask(struct pbl_ethercat *ec) {
  if (ec->dc) {
    return PBL_ESC_AL_EVENT_SYNC0;
  }
  if (ec->out_len > 0U) {
    return PBL_ESC_AL_EVENT_SM(SM_PD_OUT);
  }

  return ec->in_len > 0U ? PBL_ESC_AL_EVENT_SM(SM_PD_IN) : 0U;
}

static uint16_t prv_check_pd_sm(struct pbl_ethercat *ec, uint8_t n, uint16_t start, uint16_t len,
                                uint8_t dir, uint16_t code) {
  struct prv_sm sm;
  bool enabled;

  if (prv_read_sm(ec, n, &sm) != 0) {
    return PBL_ETHERCAT_AL_UNSPECIFIED;
  }

  enabled = (sm.activate & PBL_ESC_SM_ACTIVATE_ENABLE) != 0U && sm.len > 0U;
  if (len == 0U) {
    return enabled ? code : PBL_ETHERCAT_AL_NO_ERROR;
  }
  if (!enabled || sm.start != start || sm.len != len ||
      (sm.control & PBL_ESC_SM_CONTROL_MODE) != PBL_ESC_SM_CONTROL_BUFFERED ||
      (sm.control & PBL_ESC_SM_CONTROL_DIR) != dir) {
    return code;
  }

  return PBL_ETHERCAT_AL_NO_ERROR;
}

static uint16_t prv_check_mbx_sm(struct pbl_ethercat *ec, uint8_t n, uint16_t start, uint16_t len,
                                 uint8_t dir) {
  struct prv_sm sm;

  if (prv_read_sm(ec, n, &sm) != 0) {
    return PBL_ETHERCAT_AL_UNSPECIFIED;
  }
  if ((sm.activate & PBL_ESC_SM_ACTIVATE_ENABLE) == 0U || sm.start != start || sm.len != len ||
      (sm.control & PBL_ESC_SM_CONTROL_MODE) != PBL_ESC_SM_CONTROL_MAILBOX ||
      (sm.control & PBL_ESC_SM_CONTROL_DIR) != dir) {
    return PBL_ETHERCAT_AL_INVALID_MBX_CONFIG;
  }

  return PBL_ETHERCAT_AL_NO_ERROR;
}

static uint16_t prv_check_dc(struct pbl_ethercat *ec) {
  uint8_t activation;
  uint8_t raw[4];

  if (pbl_esc_read(ec->cfg.esc, PBL_ESC_REG_DC_ACTIVATION, &activation, 1U) != 0) {
    return PBL_ETHERCAT_AL_UNSPECIFIED;
  }

  ec->dc = (activation & DC_SYNC0_ACTIVE) == DC_SYNC0_ACTIVE;
  if (!ec->dc) {
    return PBL_ETHERCAT_AL_NO_ERROR;
  }

  if (pbl_esc_read(ec->cfg.esc, PBL_ESC_REG_DC_SYNC0_CYCLE, raw, sizeof(raw)) != 0) {
    return PBL_ETHERCAT_AL_UNSPECIFIED;
  }
  if (pbl_get_le32(raw) < CONFIG_ETHERCAT_DC_CYCLE_MIN_US * 1000U) {
    return PBL_ETHERCAT_AL_DC_SYNC0_CYCLE;
  }

  return PBL_ETHERCAT_AL_NO_ERROR;
}

/* Watchdog of the outputs, when the master enables it on their SyncManager. */
static void prv_wd_arm(struct pbl_ethercat *ec) {
  struct prv_sm sm;

  if (ec->out_len == 0U || prv_read_sm(ec, SM_PD_OUT, &sm) != 0 ||
      (sm.control & PBL_ESC_SM_CONTROL_WD) == 0U) {
    return;
  }

  pbl_delayed_work_reschedule(&s_workq, &ec->wd_work, PBL_MSEC(CONFIG_ETHERCAT_WD_POLL_MS));
}

/* State machine */

static void prv_enter(struct pbl_ethercat *ec, uint8_t to) {
  uint8_t from = ec->state;
  uint32_t mask = PBL_ESC_AL_EVENT_CONTROL | PBL_ESC_AL_EVENT_SM_CHANGE;

  ec->state = to;

  if (to < PBL_ESC_AL_STATE_SAFEOP) {
    pbl_delayed_work_cancel(&ec->wd_work);
    ec->out_len = 0U;
    ec->in_len = 0U;
    ec->dc = false;
  }
  if (to < PBL_ESC_AL_STATE_PREOP) {
    prv_mbx_flush(ec);
  } else {
    mask |= PBL_ESC_AL_EVENT_SM(SM_MBX_OUT);
    if (ec->mbx_busy) {
      mask |= PBL_ESC_AL_EVENT_SM(SM_MBX_IN);
    }
  }
  if (to >= PBL_ESC_AL_STATE_SAFEOP) {
    mask |= prv_pd_mask(ec);
  }

  (void)prv_set_mask(ec, mask);
  (void)prv_write_status(ec);

  PBL_LOG_DBG("state %x to %x", from, to);

  if (to == PBL_ESC_AL_STATE_SAFEOP && from == PBL_ESC_AL_STATE_PREOP) {
    /* Valid inputs before the master's first read. */
    prv_cycle(ec);
  }
  if (to == PBL_ESC_AL_STATE_OP) {
    prv_wd_arm(ec);
  }
}

static void prv_fail(struct pbl_ethercat *ec, uint16_t code) {
  PBL_LOG_DBG("state %x: error %04x", ec->state, code);
  ec->error = true;
  ec->error_code = code;
  (void)prv_write_status(ec);
}

static void prv_down(struct pbl_ethercat *ec, uint8_t to) {
  uint8_t from = ec->state;

  prv_enter(ec, to);
  (void)prv_notify(ec, from, to);
}

static uint16_t prv_up(struct pbl_ethercat *ec, uint8_t to) {
  const struct pbl_ethercat_device *dev = ec->cfg.dev;
  uint16_t code;

  switch (to) {
    case PBL_ESC_AL_STATE_PREOP:
      code = prv_check_mbx_sm(ec, SM_MBX_OUT, dev->mbx_out_start, dev->mbx_out_size,
                              PBL_ESC_SM_CONTROL_WRITE);
      if (code == PBL_ETHERCAT_AL_NO_ERROR) {
        code = prv_check_mbx_sm(ec, SM_MBX_IN, dev->mbx_in_start, dev->mbx_in_size,
                                PBL_ESC_SM_CONTROL_READ);
      }
      if (code != PBL_ETHERCAT_AL_NO_ERROR) {
        return code;
      }
      return prv_notify(ec, ec->state, to);
    case PBL_ESC_AL_STATE_SAFEOP:
      ec->out_len = 0U;
      ec->in_len = 0U;
      code = prv_notify(ec, ec->state, to);
      if (code == PBL_ETHERCAT_AL_NO_ERROR) {
        code = prv_check_pd_sm(ec, SM_PD_OUT, dev->pd_out_start, ec->out_len,
                               PBL_ESC_SM_CONTROL_WRITE, PBL_ETHERCAT_AL_INVALID_OUTPUT_CONFIG);
      }
      if (code == PBL_ETHERCAT_AL_NO_ERROR) {
        code = prv_check_pd_sm(ec, SM_PD_IN, dev->pd_in_start, ec->in_len, PBL_ESC_SM_CONTROL_READ,
                               PBL_ETHERCAT_AL_INVALID_INPUT_CONFIG);
      }
      if (code == PBL_ETHERCAT_AL_NO_ERROR) {
        code = prv_check_dc(ec);
      }
      if (code != PBL_ETHERCAT_AL_NO_ERROR) {
        /* The application took the change: take it back. */
        (void)prv_notify(ec, to, ec->state);
        ec->out_len = 0U;
        ec->in_len = 0U;
        ec->dc = false;
      }
      return code;
    case PBL_ESC_AL_STATE_OP:
      return prv_notify(ec, ec->state, to);
    default:
      return PBL_ETHERCAT_AL_INVALID_STATE_CHANGE;
  }
}

static bool prv_valid_state(uint8_t state) {
  return state == PBL_ESC_AL_STATE_INIT || state == PBL_ESC_AL_STATE_PREOP ||
         state == PBL_ESC_AL_STATE_BOOT || state == PBL_ESC_AL_STATE_SAFEOP ||
         state == PBL_ESC_AL_STATE_OP;
}

static uint8_t prv_next_up(uint8_t state) {
  switch (state) {
    case PBL_ESC_AL_STATE_INIT:
      return PBL_ESC_AL_STATE_PREOP;
    case PBL_ESC_AL_STATE_PREOP:
      return PBL_ESC_AL_STATE_SAFEOP;
    case PBL_ESC_AL_STATE_SAFEOP:
      return PBL_ESC_AL_STATE_OP;
    default:
      return 0U;
  }
}

static void prv_al_control(struct pbl_ethercat *ec) {
  uint8_t raw[2];
  uint8_t req;
  uint16_t code;

  if (pbl_esc_read(ec->cfg.esc, PBL_ESC_REG_AL_CONTROL, raw, sizeof(raw)) != 0) {
    return;
  }

  req = raw[0] & PBL_ESC_AL_STATE_MASK;
  if (ec->error) {
    if ((raw[0] & PBL_ESC_AL_STATE_ERROR) == 0U) {
      return;
    }
    ec->error = false;
    ec->error_code = PBL_ETHERCAT_AL_NO_ERROR;
  }

  if (!prv_valid_state(req)) {
    prv_fail(ec, PBL_ETHERCAT_AL_UNKNOWN_STATE);
    return;
  }
  if (req == ec->state) {
    (void)prv_write_status(ec);
    return;
  }
  if (req == PBL_ESC_AL_STATE_BOOT) {
    prv_fail(ec, ec->state == PBL_ESC_AL_STATE_INIT ? PBL_ETHERCAT_AL_BOOT_NOT_SUPPORTED
                                                    : PBL_ETHERCAT_AL_INVALID_STATE_CHANGE);
    return;
  }
  if (req < ec->state) {
    prv_down(ec, req);
    return;
  }
  if (req != prv_next_up(ec->state)) {
    prv_fail(ec, PBL_ETHERCAT_AL_INVALID_STATE_CHANGE);
    return;
  }

  code = prv_up(ec, req);
  if (code != PBL_ETHERCAT_AL_NO_ERROR) {
    prv_fail(ec, code);
    return;
  }
  prv_enter(ec, req);
}

/* Local errors: from Op to SafeOp, showing the error. */
static void prv_local_error(struct pbl_ethercat *ec, uint16_t code) {
  if (ec->state == PBL_ESC_AL_STATE_OP) {
    prv_down(ec, PBL_ESC_AL_STATE_SAFEOP);
  }
  prv_fail(ec, code);
}

/* Events */

static void prv_event_work(struct pbl_work *work) {
  struct pbl_ethercat *ec = PBL_CONTAINER_OF(work, struct pbl_ethercat, event_work);

  if (!ec->started) {
    return;
  }

  for (uint32_t round = 0U; round < EVENT_ROUNDS; round++) {
    uint8_t raw[4];
    uint32_t events;

    if (pbl_esc_read(ec->cfg.esc, PBL_ESC_REG_AL_EVENT, raw, sizeof(raw)) != 0) {
      return;
    }
    events = pbl_get_le32(raw) & ec->mask;
    if (events == 0U) {
      /* Messages queued with no event pending, from another thread */
      prv_mbx_kick(ec);
      return;
    }

    if ((events & PBL_ESC_AL_EVENT_CONTROL) != 0U) {
      prv_al_control(ec);
    }
    if ((events & PBL_ESC_AL_EVENT_SM_CHANGE) != 0U) {
      prv_mbx_repeat(ec);
    }
    if ((events & PBL_ESC_AL_EVENT_SM(SM_MBX_OUT)) != 0U) {
      prv_mbx_receive(ec);
    }
    if ((events & PBL_ESC_AL_EVENT_SM(SM_MBX_IN)) != 0U) {
      struct prv_sm sm;

      if (prv_read_sm(ec, SM_MBX_IN, &sm) == 0 && (sm.status & PBL_ESC_SM_STATUS_MBX_FULL) == 0U) {
        prv_mbx_set_busy(ec, false);
      }
    }
    if ((events & PBL_ESC_AL_EVENT_SYNC0) != 0U) {
      uint8_t status;

      (void)pbl_esc_read(ec->cfg.esc, PBL_ESC_REG_DC_SYNC0_STATUS, &status, sizeof(status));
      prv_cycle(ec);
    } else if ((events & (PBL_ESC_AL_EVENT_SM(SM_PD_OUT) | PBL_ESC_AL_EVENT_SM(SM_PD_IN))) != 0U) {
      prv_cycle(ec);
    }

    prv_mbx_kick(ec);
  }
}

static void prv_esc_event(const struct pbl_esc *esc, uint32_t events, void *arg) {
  struct pbl_ethercat *ec = arg;

  pbl_work_submit(&s_workq, &ec->event_work);
}

static void prv_error_work(struct pbl_work *work) {
  struct pbl_ethercat *ec = PBL_CONTAINER_OF(work, struct pbl_ethercat, error_work);
  uint16_t code = ec->local_error;

  if (ec->started && code != PBL_ETHERCAT_AL_NO_ERROR) {
    ec->local_error = PBL_ETHERCAT_AL_NO_ERROR;
    prv_local_error(ec, code);
  }
}

static void prv_wd_work(struct pbl_work *work) {
  struct pbl_ethercat *ec = PBL_CONTAINER_OF(work, struct pbl_ethercat, wd_work.work);
  uint8_t status;

  if (!ec->started || ec->state != PBL_ESC_AL_STATE_OP) {
    return;
  }

  if (pbl_esc_read(ec->cfg.esc, PBL_ESC_REG_WD_STATUS_PD, &status, sizeof(status)) == 0 &&
      (status & WD_STATUS_OK) == 0U) {
    PBL_LOG_WRN("outputs watchdog expired");
    prv_local_error(ec, PBL_ETHERCAT_AL_SM_WATCHDOG);
    return;
  }

  pbl_delayed_work_schedule_next(&ec->wd_work, pbl_ms_to_ticks(CONFIG_ETHERCAT_WD_POLL_MS));
}

static void prv_start_work(struct pbl_work *work) {
  struct pbl_ethercat *ec = PBL_CONTAINER_OF(work, struct pbl_ethercat, event_work);
  uint8_t dl_status;

  pbl_work_init(&ec->event_work, prv_event_work);

  if (pbl_esc_read(ec->cfg.esc, PBL_ESC_REG_DL_STATUS, &dl_status, sizeof(dl_status)) == 0 &&
      (dl_status & PBL_BIT(0)) == 0U) {
    PBL_LOG_WRN("SII not loaded: the EEPROM may need programming");
  }

  ec->state = PBL_ESC_AL_STATE_INIT;
  ec->error = false;
  prv_enter(ec, PBL_ESC_AL_STATE_INIT);
  prv_event_work(&ec->event_work);
}

/* API */

static void prv_thread_start(void) {
  (void)pbl_mutex_lock(&s_thread_lock, PBL_FOREVER);
  if (!s_thread_started) {
    const struct pbl_thread_attr attr = {
      .name = "EtherCAT",
      .entry = pbl_workq_thread,
      .arg = &s_workq,
      .prio = CONFIG_ETHERCAT_THREAD_PRIO,
      .privileged = true,
      .stack = s_stack,
      .stack_size = sizeof(s_stack),
    };

    s_workq.thread = &s_thread;
    (void)pbl_thread_create(&s_thread, &attr);
    s_thread_started = true;
  }
  pbl_mutex_unlock(&s_thread_lock);
}

int pbl_ethercat_init(struct pbl_ethercat *ec, const struct pbl_ethercat_config *cfg) {
  const struct pbl_ethercat_device *dev = cfg->dev;

  if (cfg->esc == nullptr || dev == nullptr) {
    return -EINVAL;
  }
  if (dev->mbx_out_size <= PBL_ETHERCAT_MBX_HDR_LEN ||
      dev->mbx_out_size > CONFIG_ETHERCAT_MBX_SIZE_MAX ||
      dev->mbx_in_size <= PBL_ETHERCAT_MBX_HDR_LEN ||
      dev->mbx_in_size > CONFIG_ETHERCAT_MBX_SIZE_MAX) {
    return -EINVAL;
  }

  memset(ec, 0, sizeof(*ec));
  ec->cfg = *cfg;
  ec->state = PBL_ESC_AL_STATE_INIT;
  pbl_mutex_init(&ec->lock);
  pbl_work_init(&ec->event_work, prv_event_work);
  pbl_work_init(&ec->error_work, prv_error_work);
  pbl_delayed_work_init(&ec->wd_work, prv_wd_work);

  prv_thread_start();

  return 0;
}

int pbl_ethercat_mbx_register(struct pbl_ethercat *ec,
                              const struct pbl_ethercat_mbx_handler *handler) {
  size_t free_slot = CONFIG_ETHERCAT_MBX_HANDLERS;

  for (size_t i = 0U; i < CONFIG_ETHERCAT_MBX_HANDLERS; i++) {
    if (ec->handlers[i] == nullptr) {
      free_slot = PBL_MIN(free_slot, i);
    } else if (ec->handlers[i]->type == handler->type) {
      return -EALREADY;
    }
  }
  if (free_slot == CONFIG_ETHERCAT_MBX_HANDLERS) {
    return -ENOSPC;
  }

  ec->handlers[free_slot] = handler;

  return 0;
}

int pbl_ethercat_start(struct pbl_ethercat *ec) {
  const struct pbl_ethercat_device *dev = ec->cfg.dev;
  int ret;

  if (ec->started) {
    return -EALREADY;
  }

  if (dev->sii != nullptr) {
    ret = pbl_esc_set_sii(ec->cfg.esc, dev->sii, dev->sii_len);
    if (ret != 0 && ret != -ENOTSUP) {
      return ret;
    }
  }

  ret = pbl_esc_set_callback(ec->cfg.esc, prv_esc_event, ec);
  if (ret != 0) {
    return ret;
  }

  ec->started = true;
  pbl_work_init(&ec->event_work, prv_start_work);
  pbl_work_submit(&s_workq, &ec->event_work);

  return 0;
}

int pbl_ethercat_stop(struct pbl_ethercat *ec) {
  uint8_t status = PBL_ESC_AL_STATE_INIT;
  int ret;

  if (!ec->started) {
    return 0;
  }

  ret = pbl_esc_set_callback(ec->cfg.esc, nullptr, nullptr);
  ec->started = false;
  (void)pbl_work_cancel_sync(&ec->event_work);
  (void)pbl_work_cancel_sync(&ec->error_work);
  (void)pbl_delayed_work_cancel_sync(&ec->wd_work);
  pbl_work_init(&ec->event_work, prv_event_work);

  if (ec->state != PBL_ESC_AL_STATE_INIT) {
    uint8_t from = ec->state;

    ec->state = PBL_ESC_AL_STATE_INIT;
    (void)prv_notify(ec, from, PBL_ESC_AL_STATE_INIT);
  }
  prv_mbx_flush(ec);
  (void)prv_set_mask(ec, 0U);
  (void)pbl_esc_write(ec->cfg.esc, PBL_ESC_REG_AL_STATUS, &status, sizeof(status));

  return ret;
}

uint8_t pbl_ethercat_state(struct pbl_ethercat *ec) {
  return ec->state;
}

int pbl_ethercat_set_pd_size(struct pbl_ethercat *ec, size_t out_len, size_t in_len) {
  if (out_len > CONFIG_ETHERCAT_PD_SIZE_MAX || in_len > CONFIG_ETHERCAT_PD_SIZE_MAX) {
    return -ENOSPC;
  }

  ec->out_len = (uint16_t)out_len;
  ec->in_len = (uint16_t)in_len;
  memset(ec->pd_in, 0, sizeof(ec->pd_in));

  return 0;
}

size_t pbl_ethercat_mbx_max(struct pbl_ethercat *ec) {
  const struct pbl_ethercat_device *dev = ec->cfg.dev;

  return PBL_MIN(dev->mbx_in_size, dev->mbx_out_size) - PBL_ETHERCAT_MBX_HDR_LEN;
}

int pbl_ethercat_mbx_send(struct pbl_ethercat *ec, uint8_t type, const uint8_t *data, size_t len) {
  int ret;

  if (len > pbl_ethercat_mbx_max(ec)) {
    return -EMSGSIZE;
  }
  if (ec->state < PBL_ESC_AL_STATE_PREOP) {
    return -ENOTCONN;
  }

  ret = prv_mbx_queue(ec, type, data, len, nullptr, 0U);
  if (ret != 0) {
    return ret;
  }

  pbl_work_submit(&s_workq, &ec->event_work);

  return 0;
}

int pbl_ethercat_error(struct pbl_ethercat *ec, uint16_t code) {
  ec->local_error = code;
  pbl_work_submit(&s_workq, &ec->error_work);

  return 0;
}

#if UNITTEST
void pbl_ethercat_reset_for_test(void) {
  memset(&s_thread, 0, sizeof(s_thread));
  pbl_workq_init(&s_workq);
  s_thread_started = false;
}
#endif
