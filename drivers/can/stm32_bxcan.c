/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/can/stm32_bxcan.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/types.h>
#include <pbl/kernel/work.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

#include <hardware/gd32_can.h>

#define FILTERS_MASK PBL_GENMASK(PBL_CAN_STM32_BXCAN_NUM_FILTERS - 1U, 0)

#define IER_ENABLES                                                                  \
  (CAN_IER_TMEIE | CAN_IER_FMPIE0 | CAN_IER_FOVIE0 | CAN_IER_EWGIE | CAN_IER_EPVIE | \
   CAN_IER_BOFIE | CAN_IER_LECIE | CAN_IER_ERRIE)

// The controller acknowledges the initialization mode once the frame on the bus ends, and leaves
// it after 11 recessive bits: a frame at 10 kbit/s takes 13 ms
#define MODE_TIMEOUT_US 50000U

#define FIFO_DEPTH         3U
#define RELEASE_TIMEOUT_US 100U

// How often the state is read again while not error active, and the acknowledge of the
// initialization mode while recovering from bus off
#define STATE_POLL_MS   100U
#define RECOVER_POLL_MS 1U

const struct pbl_can_timing_limits pbl_can_stm32_bxcan_limits = {
  .tseg1_min = 1U,
  .tseg1_max = PBL_FIELD_GET(CAN_BTR_TS1_MASK, UINT32_MAX) + 1U,
  .tseg2_min = 1U,
  .tseg2_max = PBL_FIELD_GET(CAN_BTR_TS2_MASK, UINT32_MAX) + 1U,
  .sjw_max = PBL_FIELD_GET(CAN_BTR_SJW_MASK, UINT32_MAX) + 1U,
  .prescaler_min = 1U,
  .prescaler_max = PBL_FIELD_GET(CAN_BTR_BRP_MASK, UINT32_MAX) + 1U,
};

static inline const struct pbl_can_stm32_bxcan *prv_c(const struct pbl_can *can) {
  return PBL_CONTAINER_OF(can, struct pbl_can_stm32_bxcan, can);
}

static inline uint32_t prv_read(const struct pbl_can_stm32_bxcan *c, uint32_t offset) {
  return pbl_readl(c->base + offset);
}

static inline void prv_write(const struct pbl_can_stm32_bxcan *c, uint32_t offset, uint32_t val) {
  pbl_writel(val, c->base + offset);
}

static int prv_init_mode(const struct pbl_can_stm32_bxcan *c, bool on) {
  uint32_t mcr = c->state->mcr | (on ? CAN_MCR_INRQ : 0U);

  prv_write(c, CAN_MCR, mcr);
  return PBL_POLL_BUSY_US(((prv_read(c, CAN_MSR) & CAN_MSR_INAK) != 0U) == on, 0U, MODE_TIMEOUT_US);
}

static uint32_t prv_id_reg(uint32_t id, bool ide) {
  return ide ? (PBL_FIELD_PREP(CAN_ID_EXID_MASK, id) | CAN_ID_IDE)
             : PBL_FIELD_PREP(CAN_ID_STID_MASK, id);
}

static struct pbl_can_err_cnt prv_err_cnt(uint32_t esr) {
  if ((esr & CAN_ESR_BOFF) != 0U) {
    return (struct pbl_can_err_cnt){.tx = UINT8_MAX};
  }

  return (struct pbl_can_err_cnt){
    .tx = (uint8_t)PBL_FIELD_GET(CAN_ESR_TEC_MASK, esr),
    .rx = (uint8_t)PBL_FIELD_GET(CAN_ESR_REC_MASK, esr),
  };
}

static enum pbl_can_bus_state prv_bus_state(uint32_t esr) {
  if ((esr & CAN_ESR_BOFF) != 0U) {
    return PBL_CAN_STATE_BUS_OFF;
  }
  if ((esr & CAN_ESR_EPVF) != 0U) {
    return PBL_CAN_STATE_ERROR_PASSIVE;
  }
  if ((esr & CAN_ESR_EWGF) != 0U) {
    return PBL_CAN_STATE_ERROR_WARNING;
  }
  return PBL_CAN_STATE_ERROR_ACTIVE;
}

static void prv_tx_complete(const struct pbl_can_stm32_bxcan *c, uint32_t n, int status) {
  struct pbl_can_stm32_bxcan_mailbox *mb = &c->state->tx[n];

  if (!mb->busy) {
    return;
  }

  mb->busy = false;
  pbl_can_tx_done(&c->can, mb->cb, mb->arg, status);
}

// The mailboxes are emptied, and their frames complete now: what their requests end as is dropped
static void prv_tx_flush(const struct pbl_can_stm32_bxcan *c, int status) {
  for (uint32_t n = 0U; n < PBL_CAN_STM32_BXCAN_NUM_MAILBOXES; n++) {
    prv_write(c, CAN_TSR, CAN_TSR_ABRQ(n));
    prv_tx_complete(c, n, status);
  }
}

// No interrupt tells that the errors are over: the state is read again once a frame goes through,
// and at a low rate until it is error active. Error passive, the errors of a bus with no other
// node repeat with nothing new to say
static void prv_update_state(const struct pbl_can_stm32_bxcan *c) {
  struct pbl_can_stm32_bxcan_state *state = c->state;
  uint32_t esr = prv_read(c, CAN_ESR);
  enum pbl_can_bus_state bus_state = prv_bus_state(esr);

  if (prv_read(c, CAN_IER) == 0U) {
    return;
  }

  if (bus_state != PBL_CAN_STATE_ERROR_ACTIVE) {
    (void)pbl_delayed_work_schedule(&pbl_sys_workq, &state->poll, PBL_MSEC(STATE_POLL_MS));
  }

  if (bus_state == state->bus_state) {
    return;
  }

  state->bus_state = bus_state;
  if (bus_state == PBL_CAN_STATE_BUS_OFF) {
    prv_tx_flush(c, -ENETDOWN);
  }

  prv_write(
      c, CAN_IER,
      (bus_state >= PBL_CAN_STATE_ERROR_PASSIVE) ? (IER_ENABLES & ~CAN_IER_LECIE) : IER_ENABLES);
  pbl_can_report_state(&c->can, bus_state, prv_err_cnt(esr));
}

static void prv_poll_work(struct pbl_work *work) {
  struct pbl_can_stm32_bxcan_state *state =
      PBL_CONTAINER_OF(work, struct pbl_can_stm32_bxcan_state, poll.work);
  const struct pbl_can_stm32_bxcan *c = state->dev;

  pbl_irq_lock();

  if (prv_read(c, CAN_IER) == 0U) {
    pbl_irq_unlock();
    return;
  }

  // Bus off ends 128 idle frames after the initialization mode is left
  if (state->recovering && (prv_read(c, CAN_MSR) & CAN_MSR_INAK) != 0U) {
    state->recovering = false;
    prv_write(c, CAN_MCR, state->mcr);
  }

  prv_update_state(c);
  if (state->recovering) {
    (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &state->poll, PBL_MSEC(RECOVER_POLL_MS));
  }

  pbl_irq_unlock();
}

void pbl_can_stm32_bxcan_tx_irq_handler(const struct pbl_can_stm32_bxcan *c) {
  struct pbl_can_stm32_bxcan_state *state = c->state;
  uint32_t tsr = prv_read(c, CAN_TSR);
  bool sent = false;

  for (uint32_t n = 0U; n < PBL_CAN_STM32_BXCAN_NUM_MAILBOXES; n++) {
    if ((tsr & CAN_TSR_RQCP(n)) == 0U) {
      continue;
    }

    prv_write(c, CAN_TSR, CAN_TSR_RQCP(n));
    if ((tsr & CAN_TSR_ALST(n)) != 0U && state->tx[n].busy) {
      pbl_can_report_error(&c->can, PBL_CAN_ERROR_ARBITRATION_LOST);
    }

    if ((tsr & CAN_TSR_TXOK(n)) != 0U) {
      sent = true;
      prv_tx_complete(c, n, 0);
    } else {
      prv_tx_complete(c, n, state->tx[n].aborted ? -ECANCELED : -EIO);
    }
  }

  if (sent && state->bus_state != PBL_CAN_STATE_ERROR_ACTIVE) {
    prv_update_state(c);
  }
}

void pbl_can_stm32_bxcan_rx0_irq_handler(const struct pbl_can_stm32_bxcan *c) {
  bool received = false;

  // Stopped since the interrupt was raised
  if (prv_read(c, CAN_IER) == 0U) {
    return;
  }

  if ((prv_read(c, CAN_RF0R) & CAN_RF0R_FOVR) != 0U) {
    prv_write(c, CAN_RF0R, CAN_RF0R_FOVR);
    pbl_can_report_error(&c->can, PBL_CAN_ERROR_RX_OVERRUN);
  }

  while ((prv_read(c, CAN_RF0R) & (CAN_RF0R_FMP_MASK | CAN_RF0R_RFOM)) != 0U) {
    struct pbl_can_frame frame = {0};
    uint32_t rir;

    // The frame released is on its way out of the FIFO
    if ((prv_read(c, CAN_RF0R) & CAN_RF0R_RFOM) != 0U) {
      continue;
    }

    rir = prv_read(c, CAN_RI0R);
    if ((rir & CAN_ID_IDE) != 0U) {
      frame.flags |= PBL_CAN_FRAME_IDE;
      frame.id = PBL_FIELD_GET(CAN_ID_EXID_MASK, rir);
    } else {
      frame.id = PBL_FIELD_GET(CAN_ID_STID_MASK, rir);
    }
    frame.len =
        (uint8_t)PBL_MIN(PBL_FIELD_GET(CAN_DT_DLC_MASK, prv_read(c, CAN_RDT0R)), PBL_CAN_MAX_LEN);
    if ((rir & CAN_ID_RTR) != 0U) {
      frame.flags |= PBL_CAN_FRAME_RTR;
    } else {
      pbl_put_le32(prv_read(c, CAN_RDL0R), &frame.data[0]);
      pbl_put_le32(prv_read(c, CAN_RDH0R), &frame.data[4]);
    }

    prv_write(c, CAN_RF0R, CAN_RF0R_RFOM);
    received = true;
    pbl_can_receive(&c->can, &frame);
  }

  if (received && c->state->bus_state != PBL_CAN_STATE_ERROR_ACTIVE) {
    prv_update_state(c);
  }
}

void pbl_can_stm32_bxcan_sce_irq_handler(const struct pbl_can_stm32_bxcan *c) {
  uint32_t esr = prv_read(c, CAN_ESR);

  prv_write(c, CAN_MSR, CAN_MSR_ERRI);
  prv_write(c, CAN_ESR, PBL_FIELD_PREP(CAN_ESR_LEC_MASK, CAN_LEC_NONE));

  switch (PBL_FIELD_GET(CAN_ESR_LEC_MASK, esr)) {
    case CAN_LEC_STUFF:
      pbl_can_report_error(&c->can, PBL_CAN_ERROR_STUFF);
      break;
    case CAN_LEC_FORM:
      pbl_can_report_error(&c->can, PBL_CAN_ERROR_FORM);
      break;
    case CAN_LEC_ACK:
      pbl_can_report_error(&c->can, PBL_CAN_ERROR_ACK);
      break;
    case CAN_LEC_BIT_RECESSIVE:
    case CAN_LEC_BIT_DOMINANT:
      pbl_can_report_error(&c->can, PBL_CAN_ERROR_BIT);
      break;
    case CAN_LEC_CRC:
      pbl_can_report_error(&c->can, PBL_CAN_ERROR_CRC);
      break;
    default:
      break;
  }

  prv_update_state(c);
}

static int prv_init(const struct pbl_can *can) {
  const struct pbl_can_stm32_bxcan *c = prv_c(can);
  int ret;

  c->state->dev = c;
  pbl_delayed_work_init(&c->state->poll, prv_poll_work);

  ret = pbl_clk_init(&c->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&c->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(&c->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  // Out of the sleep mode the controller resets to
  prv_write(c, CAN_IER, 0U);
  ret = prv_init_mode(c, true);
  if (ret != 0) {
    return ret;
  }

  pbl_irq_enable(c->irq_tx);
  pbl_irq_enable(c->irq_rx0);
  pbl_irq_enable(c->irq_sce);

  return 0;
}

static int prv_get_core_clock(const struct pbl_can *can, uint32_t *rate) {
  const struct pbl_can_stm32_bxcan *c = prv_c(can);
  uint64_t rate_mhz;
  int ret;

  ret = pbl_clk_get_rate(&c->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  *rate = (uint32_t)(rate_mhz / 1000U);

  return 0;
}

static int prv_configure(const struct pbl_can *can, const struct pbl_can_timing *nominal,
                         const struct pbl_can_timing *data, uint32_t mode) {
  struct pbl_can_stm32_bxcan_state *state = prv_c(can)->state;

  (void)data;

  state->btr = PBL_FIELD_PREP(CAN_BTR_BRP_MASK, nominal->prescaler - 1U) |
               PBL_FIELD_PREP(CAN_BTR_TS1_MASK, nominal->tseg1 - 1U) |
               PBL_FIELD_PREP(CAN_BTR_TS2_MASK, nominal->tseg2 - 1U) |
               PBL_FIELD_PREP(CAN_BTR_SJW_MASK, nominal->sjw - 1U);
  if ((mode & PBL_CAN_MODE_LOOPBACK) != 0U) {
    state->btr |= CAN_BTR_LBKM;
  }
  if ((mode & PBL_CAN_MODE_LISTEN_ONLY) != 0U) {
    state->btr |= CAN_BTR_SILM;
  }

  // Frames go out in the order they were queued, and a full FIFO keeps the frames it holds
  state->mcr = CAN_MCR_TXFP | CAN_MCR_RFLM;
  if ((mode & PBL_CAN_MODE_ONE_SHOT) != 0U) {
    state->mcr |= CAN_MCR_NART;
  }
  if ((mode & PBL_CAN_MODE_MANUAL_RECOVERY) == 0U) {
    state->mcr |= CAN_MCR_ABOM;
  }

  return 0;
}

static int prv_set_filter(const struct pbl_can *can, uint8_t idx,
                          const struct pbl_can_filter *filter) {
  struct pbl_can_stm32_bxcan_state *state = prv_c(can)->state;

  if (filter != nullptr) {
    state->filters[idx] = *filter;
    state->filters_enabled |= PBL_BIT(idx);
  } else {
    state->filters_enabled &= ~PBL_BIT(idx);
  }

  return 0;
}

// A bank each, as an identifier and a mask of 32 bits, with the IDE bit always compared. No filter
// set, the first bank takes every frame
static void prv_write_filters(const struct pbl_can_stm32_bxcan *c) {
  const struct pbl_can_stm32_bxcan_state *state = c->state;
  uint32_t active = (state->filters_enabled != 0U) ? state->filters_enabled : PBL_BIT(0);

  prv_write(c, CAN_FMR, prv_read(c, CAN_FMR) | CAN_FMR_FINIT);
  prv_write(c, CAN_FA1R, prv_read(c, CAN_FA1R) & ~FILTERS_MASK);
  prv_write(c, CAN_FM1R, prv_read(c, CAN_FM1R) & ~FILTERS_MASK);
  prv_write(c, CAN_FS1R, prv_read(c, CAN_FS1R) | FILTERS_MASK);
  prv_write(c, CAN_FFA1R, prv_read(c, CAN_FFA1R) & ~FILTERS_MASK);

  if (state->filters_enabled == 0U) {
    prv_write(c, CAN_FR1(0U), 0U);
    prv_write(c, CAN_FR2(0U), 0U);
  }

  for (uint32_t i = 0U; i < PBL_CAN_STM32_BXCAN_NUM_FILTERS; i++) {
    const struct pbl_can_filter *f = &state->filters[i];
    bool ide = (f->flags & PBL_CAN_FRAME_IDE) != 0U;

    if ((state->filters_enabled & PBL_BIT(i)) == 0U) {
      continue;
    }

    prv_write(c, CAN_FR1(i), prv_id_reg(f->id, ide));
    prv_write(c, CAN_FR2(i), prv_id_reg(f->mask, ide) | CAN_ID_IDE);
  }

  prv_write(c, CAN_FA1R, prv_read(c, CAN_FA1R) | active);
  prv_write(c, CAN_FMR, prv_read(c, CAN_FMR) & ~CAN_FMR_FINIT);
}

// The frames left by the last start went through the filters it had
static int prv_rx_flush(const struct pbl_can_stm32_bxcan *c) {
  for (uint32_t n = 0U; n < FIFO_DEPTH; n++) {
    int ret;

    if ((prv_read(c, CAN_RF0R) & CAN_RF0R_FMP_MASK) == 0U) {
      break;
    }

    prv_write(c, CAN_RF0R, CAN_RF0R_RFOM);
    ret = PBL_POLL_BUSY_US((prv_read(c, CAN_RF0R) & CAN_RF0R_RFOM) == 0U, 0U, RELEASE_TIMEOUT_US);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

static int prv_start(const struct pbl_can *can) {
  const struct pbl_can_stm32_bxcan *c = prv_c(can);
  struct pbl_can_stm32_bxcan_state *state = c->state;
  int ret;

  ret = prv_init_mode(c, true);
  if (ret != 0) {
    return ret;
  }

  ret = prv_rx_flush(c);
  if (ret != 0) {
    return ret;
  }

  prv_write(c, CAN_BTR, state->btr);
  prv_write_filters(c);

  for (uint32_t n = 0U; n < PBL_CAN_STM32_BXCAN_NUM_MAILBOXES; n++) {
    state->tx[n].busy = false;
    prv_write(c, CAN_TSR, CAN_TSR_RQCP(n));
  }
  prv_write(c, CAN_RF0R, CAN_RF0R_FOVR);
  prv_write(c, CAN_MSR, CAN_MSR_ERRI);
  prv_write(c, CAN_ESR, PBL_FIELD_PREP(CAN_ESR_LEC_MASK, CAN_LEC_NONE));
  state->bus_state = PBL_CAN_STATE_ERROR_ACTIVE;
  state->recovering = false;

  ret = prv_init_mode(c, false);
  if (ret != 0) {
    (void)prv_init_mode(c, true);
    return -EIO;
  }

  prv_write(c, CAN_IER, IER_ENABLES);

  // The error counters outlive the initialization mode
  pbl_irq_lock();
  prv_update_state(c);
  pbl_irq_unlock();

  return 0;
}

// The initialization mode is acknowledged once the frame on the bus ends: start waits for it
static void prv_stop(const struct pbl_can *can) {
  const struct pbl_can_stm32_bxcan *c = prv_c(can);
  struct pbl_can_stm32_bxcan_state *state = c->state;

  prv_write(c, CAN_IER, 0U);
  (void)pbl_delayed_work_cancel(&state->poll);
  pbl_irq_lock();
  prv_tx_flush(c, -ENETDOWN);
  pbl_irq_unlock();
  prv_write(c, CAN_MCR, state->mcr | CAN_MCR_INRQ);
}

static int prv_send(const struct pbl_can *can, const struct pbl_can_frame *frame,
                    pbl_can_tx_callback_t cb, void *arg) {
  const struct pbl_can_stm32_bxcan *c = prv_c(can);
  struct pbl_can_stm32_bxcan_state *state = c->state;
  bool rtr = (frame->flags & PBL_CAN_FRAME_RTR) != 0U;
  uint32_t tsr, n;

  pbl_irq_lock();

  if ((prv_read(c, CAN_MSR) & CAN_MSR_INAK) != 0U) {
    pbl_irq_unlock();
    return -ENETDOWN;
  }

  tsr = prv_read(c, CAN_TSR);
  for (n = 0U; n < PBL_CAN_STM32_BXCAN_NUM_MAILBOXES; n++) {
    if (!state->tx[n].busy && (tsr & CAN_TSR_TME(n)) != 0U) {
      break;
    }
  }
  if (n == PBL_CAN_STM32_BXCAN_NUM_MAILBOXES) {
    pbl_irq_unlock();
    return -EBUSY;
  }

  state->tx[n] = (struct pbl_can_stm32_bxcan_mailbox){.cb = cb, .arg = arg, .busy = true};

  prv_write(c, CAN_TDTR(n), PBL_FIELD_PREP(CAN_DT_DLC_MASK, frame->len));
  prv_write(c, CAN_TDLR(n), rtr ? 0U : pbl_get_le32(&frame->data[0]));
  prv_write(c, CAN_TDHR(n), rtr ? 0U : pbl_get_le32(&frame->data[4]));
  prv_write(c, CAN_TIR(n),
            prv_id_reg(frame->id, (frame->flags & PBL_CAN_FRAME_IDE) != 0U) |
                (rtr ? CAN_ID_RTR : 0U) | CAN_ID_TXRQ);

  pbl_irq_unlock();

  return 0;
}

// A frame on the bus goes on: its request completes once it ends, sent or not
static void prv_abort(const struct pbl_can *can, pbl_can_tx_callback_t cb, void *arg) {
  const struct pbl_can_stm32_bxcan *c = prv_c(can);
  struct pbl_can_stm32_bxcan_state *state = c->state;

  for (uint32_t n = 0U; n < PBL_CAN_STM32_BXCAN_NUM_MAILBOXES; n++) {
    struct pbl_can_stm32_bxcan_mailbox *mb = &state->tx[n];

    if (mb->busy && mb->cb == cb && mb->arg == arg) {
      mb->aborted = true;
      prv_write(c, CAN_TSR, CAN_TSR_ABRQ(n));
    }
  }
}

// The initialization mode is requested, and left from the work queue once acknowledged
static int prv_recover(const struct pbl_can *can) {
  const struct pbl_can_stm32_bxcan *c = prv_c(can);
  struct pbl_can_stm32_bxcan_state *state = c->state;

  if ((prv_read(c, CAN_ESR) & CAN_ESR_BOFF) == 0U) {
    return 0;
  }

  state->recovering = true;
  prv_write(c, CAN_MCR, state->mcr | CAN_MCR_INRQ);
  (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &state->poll, PBL_MSEC(RECOVER_POLL_MS));

  return 0;
}

static int prv_get_state(const struct pbl_can *can, enum pbl_can_bus_state *state,
                         struct pbl_can_err_cnt *cnt) {
  uint32_t esr = prv_read(prv_c(can), CAN_ESR);

  *state = prv_bus_state(esr);
  *cnt = prv_err_cnt(esr);

  return 0;
}

const struct pbl_can_ops pbl_can_stm32_bxcan_ops = {
  .init = prv_init,
  .get_core_clock = prv_get_core_clock,
  .configure = prv_configure,
  .set_filter = prv_set_filter,
  .start = prv_start,
  .stop = prv_stop,
  .send = prv_send,
  .abort = prv_abort,
  .get_state = prv_get_state,
  .recover = prv_recover,
};

#include PBL_DT_INSTANCES(gd_gd32e507_can)
