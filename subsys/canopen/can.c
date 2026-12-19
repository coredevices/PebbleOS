/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "canopen_internal.h"

#include <errno.h>
#include <inttypes.h>
#include <string.h>

#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DECLARE(canopen, CONFIG_CANOPEN_LOG_LEVEL);

#define NMT_CS_START      0x01U
#define NMT_CS_STOP       0x02U
#define NMT_CS_PRE_OP     0x80U
#define NMT_CS_RESET_NODE 0x81U
#define NMT_CS_RESET_COMM 0x82U

#define ERR_BEHAV_PRE_OP  0U
#define ERR_BEHAV_STOPPED 2U

/* Transmission */

static void prv_tx_kick(struct pbl_canopen *co);

static void prv_tx_done(const struct pbl_can *can, int status, void *arg) {
  struct pbl_canopen *co = arg;

  pbl_work_submit(&pbl_canopen__workq, &co->can.tx_work);
}

static void prv_tx_kick(struct pbl_canopen *co) {
  struct pbl_canopen__can *c = &co->can;

  while (c->tx_count > 0U) {
    const struct pbl_canopen__frame *f = &c->tx_buf[c->tx_head];
    struct pbl_can_frame frame = {
      .id = f->id,
      .flags = f->flags,
      .len = f->len,
    };
    int ret;

    memcpy(frame.data, f->data, f->len);
    ret = pbl_can_send(co->cfg.can, &frame, PBL_NO_WAIT, prv_tx_done, co);
    if (ret == -EAGAIN) {
      break;
    }
    if (ret != 0) {
      PBL_LOG_DBG("frame %03" PRIx32 " not sent (%d)", f->id, ret);
    }

    c->tx_head = (uint8_t)((c->tx_head + 1U) % CONFIG_CANOPEN_TX_QUEUE_SIZE);
    c->tx_count--;
  }
}

static void prv_tx_work(struct pbl_work *work) {
  struct pbl_canopen *co = PBL_CONTAINER_OF(work, struct pbl_canopen, can.tx_work);

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  if (co->started) {
    prv_tx_kick(co);
  }
  pbl_mutex_unlock(&co->lock);
}

void pbl_canopen__send(struct pbl_canopen *co, uint32_t id, const uint8_t *data, uint8_t len) {
  struct pbl_canopen__can *c = &co->can;
  struct pbl_canopen__frame *f;

  if (c->tx_count == CONFIG_CANOPEN_TX_QUEUE_SIZE) {
    c->tx_overruns++;
    return;
  }

  f = &c->tx_buf[(c->tx_head + c->tx_count) % CONFIG_CANOPEN_TX_QUEUE_SIZE];
  f->id = id & PBL_CAN_EXT_ID_MASK;
  f->flags = (id & PBL_CANOPEN__COB_EXT) != 0U ? PBL_CAN_FRAME_IDE : 0U;
  f->len = len;
  memcpy(f->data, data, len);
  c->tx_count++;

  prv_tx_kick(co);
}

/* Heartbeat */

static void prv_hb_send(struct pbl_canopen *co) {
  uint8_t state = (uint8_t)co->nmt;

  pbl_canopen__send(co, PBL_CANOPEN__COB_HEARTBEAT + co->cfg.node_id, &state, 1U);
}

static void prv_hb_work(struct pbl_work *work) {
  struct pbl_canopen *co = PBL_CONTAINER_OF(work, struct pbl_canopen, can.heartbeat.work);
  uint32_t period;

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  period = pbl_canopen__od_get_u32(co->cfg.od, PBL_CANOPEN__IDX_HB_PRODUCER, 0U);
  if (co->started && period != 0U) {
    prv_hb_send(co);
    pbl_delayed_work_schedule_next(&co->can.heartbeat, pbl_ms_to_ticks(period));
  }
  pbl_mutex_unlock(&co->lock);
}

static void prv_hb_notify(struct pbl_canopen *co, struct pbl_canopen__hb_consumer *c,
                          enum pbl_canopen_hb_event event) {
  const struct pbl_canopen_callbacks *cb = co->cfg.cb;

  if (cb != nullptr && cb->heartbeat != nullptr) {
    cb->heartbeat(co, c->node_id, event, (enum pbl_canopen_nmt_state)c->state, co->cfg.arg);
  }
}

static void prv_hb_timeout(struct pbl_work *work) {
  struct pbl_canopen__hb_consumer *c =
      PBL_CONTAINER_OF(work, struct pbl_canopen__hb_consumer, timeout.work);
  struct pbl_canopen *co = c->co;

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  if (co->started && c->alive && c->time_ms != 0U) {
    const uint8_t msef[5] = {c->node_id};

    c->alive = false;
    PBL_LOG_DBG("node %u heartbeat lost", c->node_id);
    (void)pbl_canopen__emcy_raise(co, PBL_CANOPEN__EMCY_HEARTBEAT, PBL_CANOPEN__ERR_REG_COMM, msef);
    prv_hb_notify(co, c, PBL_CANOPEN_HB_TIMEOUT);
    pbl_canopen__comm_error(co);
  }
  pbl_mutex_unlock(&co->lock);
}

static bool prv_hb_any_lost(struct pbl_canopen *co) {
  const struct pbl_canopen_od *od = co->cfg.od;

  for (uint8_t i = 0U; i < od->num_hb_consumers; i++) {
    const struct pbl_canopen__hb_consumer *c = &od->hb_consumers[i];

    if (c->time_ms != 0U && !c->alive && c->state != PBL_CANOPEN_NMT_INITIALIZING) {
      return true;
    }
  }

  return false;
}

static void prv_hb_receive(struct pbl_canopen *co, const struct pbl_canopen__frame *f) {
  const struct pbl_canopen_od *od = co->cfg.od;
  uint8_t node_id = (uint8_t)(f->id - PBL_CANOPEN__COB_HEARTBEAT);

  if (f->len != 1U) {
    return;
  }

  for (uint8_t i = 0U; i < od->num_hb_consumers; i++) {
    struct pbl_canopen__hb_consumer *c = &od->hb_consumers[i];
    uint8_t state = f->data[0] & 0x7fU;
    bool was_lost;

    if (c->time_ms == 0U || c->node_id != node_id) {
      continue;
    }

    was_lost = !c->alive && c->state != PBL_CANOPEN_NMT_INITIALIZING;
    c->alive = true;
    pbl_delayed_work_reschedule(&pbl_canopen__workq, &c->timeout, PBL_MSEC(c->time_ms));

    if (state == PBL_CANOPEN_NMT_INITIALIZING) {
      c->state = state;
      prv_hb_notify(co, c, PBL_CANOPEN_HB_BOOT);
    } else if (state != c->state) {
      c->state = state;
      prv_hb_notify(co, c, PBL_CANOPEN_HB_STATE);
    }

    if (was_lost && !prv_hb_any_lost(co)) {
      (void)pbl_canopen__emcy_clear(co, PBL_CANOPEN__EMCY_HEARTBEAT);
    }
  }
}

uint32_t pbl_canopen__hb_consumer_check(struct pbl_canopen *co, uint8_t sub, uint32_t val) {
  const struct pbl_canopen_od *od = co->cfg.od;
  uint8_t node_id = (uint8_t)(val >> 16);

  if ((val >> 24) != 0U) {
    return PBL_CANOPEN__ABORT_VALUE;
  }
  if ((val & 0xffffU) == 0U || node_id == 0U || node_id > 127U) {
    return 0U;
  }

  for (uint8_t i = 1U; i <= od->num_hb_consumers; i++) {
    uint32_t other = pbl_canopen__od_get_u32(od, PBL_CANOPEN__IDX_HB_CONSUMER, i);

    if (i != sub && (other & 0xffffU) != 0U && (uint8_t)(other >> 16) == node_id) {
      return PBL_CANOPEN__ABORT_PARAM_INCOMPAT;
    }
  }

  return 0U;
}

void pbl_canopen__hb_config(struct pbl_canopen *co) {
  const struct pbl_canopen_od *od = co->cfg.od;
  uint32_t period = pbl_canopen__od_get_u32(od, PBL_CANOPEN__IDX_HB_PRODUCER, 0U);

  if (period != 0U) {
    pbl_delayed_work_reschedule(&pbl_canopen__workq, &co->can.heartbeat, PBL_MSEC(period));
  } else {
    pbl_delayed_work_cancel(&co->can.heartbeat);
  }

  for (uint8_t i = 0U; i < od->num_hb_consumers; i++) {
    struct pbl_canopen__hb_consumer *c = &od->hb_consumers[i];
    uint32_t val = pbl_canopen__od_get_u32(od, PBL_CANOPEN__IDX_HB_CONSUMER, i + 1U);
    uint8_t node_id = (uint8_t)(val >> 16);
    uint16_t time_ms = (uint16_t)val;

    if (node_id > 127U || node_id == 0U) {
      time_ms = 0U;
    }
    if (node_id == c->node_id && time_ms == c->time_ms) {
      continue;
    }

    pbl_delayed_work_cancel(&c->timeout);
    c->node_id = node_id;
    c->time_ms = time_ms;
    c->state = PBL_CANOPEN_NMT_INITIALIZING;
    c->alive = false;
  }
}

/* NMT */

/* Communication error: bus off, a heartbeat or the SYNC lost. */
void pbl_canopen__comm_error(struct pbl_canopen *co) {
  const struct pbl_canopen_od_entry *e =
      pbl_canopen__od_find(co->cfg.od, PBL_CANOPEN__IDX_ERR_BEHAV, 1U);
  uint8_t behavior = e != nullptr ? *(const uint8_t *)e->data : ERR_BEHAV_PRE_OP;

  if (behavior == ERR_BEHAV_PRE_OP && co->nmt == PBL_CANOPEN_NMT_OPERATIONAL) {
    pbl_canopen__set_nmt(co, PBL_CANOPEN_NMT_PRE_OPERATIONAL);
  } else if (behavior == ERR_BEHAV_STOPPED) {
    pbl_canopen__set_nmt(co, PBL_CANOPEN_NMT_STOPPED);
  }
}

static void prv_nmt_receive(struct pbl_canopen *co, const struct pbl_canopen__frame *f) {
  if (f->len != 2U || (f->data[1] != 0U && f->data[1] != co->cfg.node_id)) {
    return;
  }

  switch (f->data[0]) {
    case NMT_CS_START:
      pbl_canopen__set_nmt(co, PBL_CANOPEN_NMT_OPERATIONAL);
      break;
    case NMT_CS_STOP:
      pbl_canopen__set_nmt(co, PBL_CANOPEN_NMT_STOPPED);
      break;
    case NMT_CS_PRE_OP:
      pbl_canopen__set_nmt(co, PBL_CANOPEN_NMT_PRE_OPERATIONAL);
      break;
    case NMT_CS_RESET_NODE:
      pbl_canopen__reset(co, PBL_CANOPEN_RESET_NODE);
      break;
    case NMT_CS_RESET_COMM:
      pbl_canopen__reset(co, PBL_CANOPEN_RESET_COMM);
      break;
    default:
      break;
  }
}

/* Reception */

static void prv_dispatch(struct pbl_canopen *co, const struct pbl_canopen__frame *f) {
  uint32_t sync = pbl_canopen__od_get_u32(co->cfg.od, PBL_CANOPEN__IDX_SYNC, 0U);
  bool ext = (f->flags & PBL_CAN_FRAME_IDE) != 0U;

  if (!ext && f->id == PBL_CANOPEN__COB_NMT) {
    prv_nmt_receive(co, f);
    return;
  }

  if (co->nmt == PBL_CANOPEN_NMT_STOPPED) {
    if (!ext && f->id > PBL_CANOPEN__COB_HEARTBEAT && f->id <= PBL_CANOPEN__COB_HEARTBEAT + 127U) {
      prv_hb_receive(co, f);
    }
    return;
  }

  if (ext == ((sync & PBL_CANOPEN__COB_EXT) != 0U) && f->id == (sync & PBL_CAN_EXT_ID_MASK)) {
    pbl_canopen__sync_receive(co, f);
  } else if (!ext && f->id == PBL_CANOPEN__COB_SDO_RX + co->cfg.node_id) {
    if (f->len == 8U) {
      pbl_canopen__sdo_receive(co, f->data, f->len);
    }
  } else if (!ext && f->id > PBL_CANOPEN__COB_HEARTBEAT &&
             f->id <= PBL_CANOPEN__COB_HEARTBEAT + 127U) {
    prv_hb_receive(co, f);
  } else {
    (void)pbl_canopen__pdo_receive(co, f);
  }
}

static void prv_rx(const struct pbl_can *can, const struct pbl_can_frame *frame, void *arg) {
  struct pbl_canopen *co = arg;
  struct pbl_canopen__frame f = {
    .id = frame->id,
    .cycles = pbl_cycle_get_32(),
    .flags = frame->flags,
    .len = frame->len,
  };

  if ((frame->flags & (PBL_CAN_FRAME_FDF | PBL_CAN_FRAME_RTR)) != 0U) {
    return;
  }

  memcpy(f.data, frame->data, frame->len);
  if (pbl_msgq_put(&co->can.rxq, &f, PBL_NO_WAIT) != 0) {
    co->can.rx_overrun = true;
  }
  pbl_work_submit(&pbl_canopen__workq, &co->can.rx_work);
}

static void prv_rx_work(struct pbl_work *work) {
  struct pbl_canopen *co = PBL_CONTAINER_OF(work, struct pbl_canopen, can.rx_work);
  struct pbl_canopen__frame f;

  while (pbl_msgq_get(&co->can.rxq, &f, PBL_NO_WAIT) == 0) {
    (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
    if (co->started) {
      prv_dispatch(co, &f);
    }
    pbl_mutex_unlock(&co->lock);
  }

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  if (co->can.rx_overrun && co->started) {
    co->can.rx_overrun = false;
    co->can.rx_overruns++;
    (void)pbl_canopen__emcy_raise(co, PBL_CANOPEN__EMCY_CAN_OVERRUN, PBL_CANOPEN__ERR_REG_COMM,
                                  nullptr);
  }
  pbl_mutex_unlock(&co->lock);
}

/* Bus state */

static void prv_can_state(const struct pbl_can *can, enum pbl_can_bus_state state,
                          struct pbl_can_err_cnt cnt, void *arg) {
  struct pbl_canopen *co = arg;

  co->can.bus_state = state;
  pbl_work_submit(&pbl_canopen__workq, &co->can.state_work);
}

static void prv_state_work(struct pbl_work *work) {
  struct pbl_canopen *co = PBL_CONTAINER_OF(work, struct pbl_canopen, can.state_work);
  enum pbl_can_bus_state state = co->can.bus_state;

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  if (!co->started) {
    pbl_mutex_unlock(&co->lock);
    return;
  }

  switch (state) {
    case PBL_CAN_STATE_ERROR_PASSIVE:
      (void)pbl_canopen__emcy_raise(co, PBL_CANOPEN__EMCY_CAN_PASSIVE, PBL_CANOPEN__ERR_REG_COMM,
                                    nullptr);
      break;
    case PBL_CAN_STATE_BUS_OFF:
      (void)pbl_canopen__emcy_raise(co, PBL_CANOPEN__EMCY_BUS_OFF, PBL_CANOPEN__ERR_REG_COMM,
                                    nullptr);
      pbl_canopen__comm_error(co);
      break;
    case PBL_CAN_STATE_ERROR_ACTIVE:
    case PBL_CAN_STATE_ERROR_WARNING:
      (void)pbl_canopen__emcy_clear(co, PBL_CANOPEN__EMCY_BUS_OFF);
      (void)pbl_canopen__emcy_clear(co, PBL_CANOPEN__EMCY_CAN_PASSIVE);
      break;
    default:
      break;
  }

  prv_tx_kick(co);
  pbl_mutex_unlock(&co->lock);
}

/* Transport */

static int prv_start(struct pbl_canopen *co) {
  const struct pbl_can_config can_cfg = {.bitrate = co->cfg.bitrate};
  int ret;

  ret = pbl_can_configure(co->cfg.can, &can_cfg);
  if (ret != 0) {
    return ret;
  }

  pbl_can_set_rx_callback(co->cfg.can, prv_rx, co);
  pbl_can_set_state_callback(co->cfg.can, prv_can_state, co);
  ret = pbl_can_start(co->cfg.can);
  if (ret != 0) {
    pbl_can_set_rx_callback(co->cfg.can, nullptr, nullptr);
    pbl_can_set_state_callback(co->cfg.can, nullptr, nullptr);
    return ret;
  }

  co->can.bus_state = PBL_CAN_STATE_ERROR_ACTIVE;

  return 0;
}

static int prv_stop(struct pbl_canopen *co) {
  const struct pbl_canopen_od *od = co->cfg.od;
  int ret;

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  co->can.tx_count = 0U;
  pbl_mutex_unlock(&co->lock);

  pbl_can_set_rx_callback(co->cfg.can, nullptr, nullptr);
  pbl_can_set_state_callback(co->cfg.can, nullptr, nullptr);
  ret = pbl_can_stop(co->cfg.can);

  (void)pbl_work_cancel_sync(&co->can.rx_work);
  (void)pbl_work_cancel_sync(&co->can.tx_work);
  (void)pbl_work_cancel_sync(&co->can.state_work);
  (void)pbl_delayed_work_cancel_sync(&co->can.heartbeat);
  (void)pbl_delayed_work_cancel_sync(&co->can.emcy_inhibit);
  (void)pbl_delayed_work_cancel_sync(&co->can.sync_timeout);
  for (uint8_t i = 0U; i < od->num_hb_consumers; i++) {
    (void)pbl_delayed_work_cancel_sync(&od->hb_consumers[i].timeout);
  }
  for (uint16_t i = 0U; i < od->num_rpdos; i++) {
    (void)pbl_delayed_work_cancel_sync(&od->rpdos[i].pdo.timer);
  }
  for (uint16_t i = 0U; i < od->num_tpdos; i++) {
    (void)pbl_delayed_work_cancel_sync(&od->tpdos[i].pdo.timer);
    (void)pbl_delayed_work_cancel_sync(&od->tpdos[i].inhibit);
  }
  pbl_msgq_purge(&co->can.rxq);

  return ret;
}

static void prv_reset_begin(struct pbl_canopen *co) {
  const struct pbl_canopen_od *od = co->cfg.od;

  pbl_canopen__pdo_stop(co);
  pbl_canopen__sync_stop(co);
  pbl_delayed_work_cancel(&co->can.heartbeat);
  for (uint8_t i = 0U; i < od->num_hb_consumers; i++) {
    pbl_delayed_work_cancel(&od->hb_consumers[i].timeout);
    od->hb_consumers[i].node_id = 0U;
    od->hb_consumers[i].time_ms = 0U;
  }
  pbl_canopen__emcy_can_reset(co);
}

static void prv_reset_end(struct pbl_canopen *co) {
  uint8_t bootup = 0U;

  pbl_canopen__send(co, PBL_CANOPEN__COB_HEARTBEAT + co->cfg.node_id, &bootup, 1U);
  pbl_canopen__pdo_config_all(co);
  pbl_canopen__hb_config(co);
  pbl_canopen__set_nmt(co, PBL_CANOPEN_NMT_PRE_OPERATIONAL);
}

static void prv_nmt(struct pbl_canopen *co, enum pbl_canopen_nmt_state old) {
  if (co->nmt != PBL_CANOPEN_NMT_PRE_OPERATIONAL && co->nmt != PBL_CANOPEN_NMT_OPERATIONAL) {
    pbl_canopen__sync_stop(co);
  }
  pbl_canopen__pdo_nmt(co);
}

static void prv_sdo_send(struct pbl_canopen *co, const uint8_t *hdr, size_t hdr_len,
                         const uint8_t *data, size_t len) {
  uint8_t frame[8] = {0};

  memcpy(frame, hdr, hdr_len);
  if (len > 0U) {
    memcpy(&frame[hdr_len], data, len);
  }
  pbl_canopen__send(co, PBL_CANOPEN__COB_SDO_TX + co->cfg.node_id, frame, sizeof(frame));
}

static uint32_t prv_check(struct pbl_canopen *co, const struct pbl_canopen_od_entry *e,
                          uint32_t val) {
  switch (e->index) {
    case PBL_CANOPEN__IDX_EMCY:
      return pbl_canopen__emcy_can_check(co, val);
    case PBL_CANOPEN__IDX_SYNC:
      return (val & (PBL_CANOPEN__COB_GEN | PBL_CANOPEN__COB_INVALID)) != 0U
                 ? PBL_CANOPEN__ABORT_VALUE
                 : 0U;
    case PBL_CANOPEN__IDX_HB_CONSUMER:
      return pbl_canopen__hb_consumer_check(co, e->subindex, val);
    default:
      break;
  }

  if (e->index >= PBL_CANOPEN__IDX_RPDO_COMM && e->index < 0x1c00U) {
    return pbl_canopen__pdo_check(co, e, val);
  }

  return 0U;
}

static void prv_written(struct pbl_canopen *co, const struct pbl_canopen_od_entry *e) {
  switch (e->index) {
    case PBL_CANOPEN__IDX_HB_CONSUMER:
    case PBL_CANOPEN__IDX_HB_PRODUCER:
      pbl_canopen__hb_config(co);
      return;
    default:
      break;
  }

  if (e->index >= PBL_CANOPEN__IDX_RPDO_COMM && e->index < 0x1c00U) {
    pbl_canopen__pdo_written(co, e);
  }
}

const struct pbl_canopen__transport pbl_canopen__can = {
  .start = prv_start,
  .stop = prv_stop,
  .reset_begin = prv_reset_begin,
  .reset_end = prv_reset_end,
  .nmt = prv_nmt,
  .sdo_send = prv_sdo_send,
  .emcy_send = pbl_canopen__emcy_can_send,
  .check = prv_check,
  .written = prv_written,
  .changed = pbl_canopen__tpdo_changed,
};

void pbl_canopen__can_init(struct pbl_canopen *co) {
  const struct pbl_canopen_od *od = co->cfg.od;

  pbl_msgq_init(&co->can.rxq, co->can.rx_buf, sizeof(co->can.rx_buf[0]),
                PBL_ARRAY_SIZE(co->can.rx_buf));
  pbl_work_init(&co->can.rx_work, prv_rx_work);
  pbl_work_init(&co->can.tx_work, prv_tx_work);
  pbl_work_init(&co->can.state_work, prv_state_work);
  pbl_delayed_work_init(&co->can.heartbeat, prv_hb_work);

  for (uint8_t i = 0U; i < od->num_hb_consumers; i++) {
    struct pbl_canopen__hb_consumer *c = &od->hb_consumers[i];

    memset(c, 0, sizeof(*c));
    c->co = co;
    pbl_delayed_work_init(&c->timeout, prv_hb_timeout);
  }

  co->sdo.max = 8U;
  pbl_canopen__pdo_init(co);
  pbl_canopen__emcy_can_init(co);
}

/* Emergency */

static void prv_emcy_transmit(struct pbl_canopen *co, const struct pbl_canopen__emcy *emcy) {
  uint32_t cob = pbl_canopen__od_get_u32(co->cfg.od, PBL_CANOPEN__IDX_EMCY, 0U);
  uint16_t inhibit = (uint16_t)pbl_canopen__od_get_u32(co->cfg.od, PBL_CANOPEN__IDX_EMCY_INH, 0U);
  uint8_t data[8];

  if ((cob & PBL_CANOPEN__COB_INVALID) != 0U) {
    return;
  }

  pbl_put_le16(emcy->code, &data[0]);
  data[2] = emcy->reg;
  memcpy(&data[3], emcy->msef, sizeof(emcy->msef));
  pbl_canopen__send(co, cob, data, sizeof(data));

  if (inhibit != 0U) {
    co->can.emcy_inhibited = true;
    pbl_delayed_work_reschedule(&pbl_canopen__workq, &co->can.emcy_inhibit,
                                PBL_TICKS(PBL_US_TO_TICKS_CEIL(inhibit * 100U)));
  }
}

static void prv_emcy_inhibit_work(struct pbl_work *work) {
  struct pbl_canopen *co = PBL_CONTAINER_OF(work, struct pbl_canopen, can.emcy_inhibit.work);
  struct pbl_canopen__can *c = &co->can;

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  c->emcy_inhibited = false;
  if (co->started && c->emcy_count > 0U) {
    struct pbl_canopen__emcy emcy = c->emcy_queue[c->emcy_head];

    c->emcy_head = (uint8_t)((c->emcy_head + 1U) % CONFIG_CANOPEN_EMCY_QUEUE);
    c->emcy_count--;
    prv_emcy_transmit(co, &emcy);
  }
  pbl_mutex_unlock(&co->lock);
}

void pbl_canopen__emcy_can_init(struct pbl_canopen *co) {
  pbl_delayed_work_init(&co->can.emcy_inhibit, prv_emcy_inhibit_work);
}

void pbl_canopen__emcy_can_reset(struct pbl_canopen *co) {
  co->can.emcy_count = 0U;
  co->can.emcy_inhibited = false;
  pbl_delayed_work_cancel(&co->can.emcy_inhibit);
}

void pbl_canopen__emcy_can_send(struct pbl_canopen *co, const struct pbl_canopen__emcy *emcy) {
  struct pbl_canopen__can *c = &co->can;

  if (!c->emcy_inhibited) {
    prv_emcy_transmit(co, emcy);
    return;
  }

  if (c->emcy_count == CONFIG_CANOPEN_EMCY_QUEUE) {
    return;
  }
  c->emcy_queue[(c->emcy_head + c->emcy_count) % CONFIG_CANOPEN_EMCY_QUEUE] = *emcy;
  c->emcy_count++;
}

uint32_t pbl_canopen__emcy_can_check(struct pbl_canopen *co, uint32_t val) {
  uint32_t cur = pbl_canopen__od_get_u32(co->cfg.od, PBL_CANOPEN__IDX_EMCY, 0U);

  if ((val & PBL_CANOPEN__COB_GEN) != 0U ||
      ((val & PBL_CANOPEN__COB_EXT) == 0U && (val & PBL_CAN_EXT_ID_MASK) > PBL_CAN_STD_ID_MASK)) {
    return PBL_CANOPEN__ABORT_VALUE;
  }
  if ((cur & PBL_CANOPEN__COB_INVALID) == 0U && (val & PBL_CANOPEN__COB_INVALID) == 0U &&
      (cur & PBL_CAN_EXT_ID_MASK) != (val & PBL_CAN_EXT_ID_MASK)) {
    return PBL_CANOPEN__ABORT_VALUE;
  }

  return 0U;
}
