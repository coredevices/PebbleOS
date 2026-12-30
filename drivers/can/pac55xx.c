/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/can/pac55xx.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

// Byte registers, accessed as the words they are packed in
#define CAN_MR_OFFSET  0x00U
#define CAN_IMR_OFFSET 0x04U
#define CAN_TXBUF      0x08U
#define CAN_RXBUF      0x0cU
#define CAN_ACR        0x10U
#define CAN_AMR        0x14U
#define CAN_ECC_OFFSET 0x18U

#define CAN_MR_MASK  PBL_GENMASK(7, 0)
#define CAN_MR_AFM   PBL_BIT(0)
#define CAN_MR_LOM   PBL_BIT(1)
#define CAN_MR_RM    PBL_BIT(2)
#define CAN_CMR_AT   PBL_BIT(9)
#define CAN_CMR_TR   PBL_BIT(10)
#define CAN_SR_BS    PBL_BIT(16)
#define CAN_SR_ES    PBL_BIT(17)
#define CAN_SR_TBS   PBL_BIT(21)
#define CAN_ISR_MASK PBL_GENMASK(30, 24)
#define CAN_ISR_DOI  PBL_BIT(24)
#define CAN_ISR_BEI  PBL_BIT(25)
#define CAN_ISR_TI   PBL_BIT(26)
#define CAN_ISR_RI   PBL_BIT(27)
#define CAN_ISR_EPI  PBL_BIT(28)
#define CAN_ISR_EWI  PBL_BIT(29)
#define CAN_ISR_ALI  PBL_BIT(30)

#define CAN_IMR_MASK  PBL_GENMASK(7, 0)
#define CAN_RMC_MASK  PBL_GENMASK(12, 8)
#define CAN_BTR0_MASK PBL_GENMASK(23, 16)
#define CAN_BTR1_MASK PBL_GENMASK(31, 24)

#define CAN_BTR0_BRP_MASK   PBL_GENMASK(5, 0)
#define CAN_BTR0_SJW_MASK   PBL_GENMASK(7, 6)
#define CAN_BTR1_TSEG1_MASK PBL_GENMASK(3, 0)
#define CAN_BTR1_TSEG2_MASK PBL_GENMASK(6, 4)

#define CAN_ECC_MASK   PBL_GENMASK(7, 0)
#define CAN_ECC_EDIR   PBL_BIT(5)
#define CAN_ECC_ACKER  PBL_BIT(4)
#define CAN_ECC_FRMER  PBL_BIT(3)
#define CAN_ECC_CRCER  PBL_BIT(2)
#define CAN_ECC_STFER  PBL_BIT(1)
#define CAN_ECC_BER    PBL_BIT(0)
#define CAN_RXERR_MASK PBL_GENMASK(15, 8)
#define CAN_TXERR_MASK PBL_GENMASK(23, 16)

// Frame information, then the identifier, in the first bytes of a frame in the FIFOs
#define FRAME_INFO_FF       PBL_BIT(7)
#define FRAME_INFO_RTR      PBL_BIT(6)
#define FRAME_INFO_DLC_MASK PBL_GENMASK(3, 0)
#define FRAME_STD_HEADER    3U
#define FRAME_EXT_HEADER    5U
#define FRAME_MAX_WORDS     PBL_DIV_ROUND_UP(FRAME_EXT_HEADER + PBL_CAN_MAX_LEN, 4U)

#define IMR_ENABLES \
  (CAN_ISR_DOI | CAN_ISR_BEI | CAN_ISR_TI | CAN_ISR_RI | CAN_ISR_EPI | CAN_ISR_EWI | CAN_ISR_ALI)

// Error passive above this count, ISO 11898-1
#define ERROR_PASSIVE_LIMIT 127U

// Time quanta are pairs of PCLK periods
#define CLOCK_DIV 2U

const struct pbl_can_timing_limits pbl_can_pac55xx_limits = {
  .tseg1_min = 1U,
  .tseg1_max = PBL_FIELD_GET(CAN_BTR1_TSEG1_MASK, UINT32_MAX) + 1U,
  .tseg2_min = 1U,
  .tseg2_max = PBL_FIELD_GET(CAN_BTR1_TSEG2_MASK, UINT32_MAX) + 1U,
  .sjw_max = PBL_FIELD_GET(CAN_BTR0_SJW_MASK, UINT32_MAX) + 1U,
  .prescaler_min = 1U,
  .prescaler_max = PBL_FIELD_GET(CAN_BTR0_BRP_MASK, UINT32_MAX) + 1U,
};

static const struct pbl_can_pac55xx *prv_c(const struct pbl_can *can) {
  return PBL_CONTAINER_OF(can, const struct pbl_can_pac55xx, can);
}

static inline uint32_t prv_read(const struct pbl_can_pac55xx *c, uint32_t offset) {
  return pbl_readl(c->base + offset);
}

static inline void prv_write(const struct pbl_can_pac55xx *c, uint32_t offset, uint32_t val) {
  pbl_writel(val, c->base + offset);
}

// MR, with a command and the interrupt flags to clear: CMR and ISR read back zeros once written
static void prv_mr_write(const struct pbl_can_pac55xx *c, uint32_t mr, uint32_t cmd,
                         uint32_t clear) {
  prv_write(c, CAN_MR_OFFSET, (mr & CAN_MR_MASK) | cmd | (clear & CAN_ISR_MASK));
}

static void prv_cmd(const struct pbl_can_pac55xx *c, uint32_t cmd) {
  prv_mr_write(c, prv_read(c, CAN_MR_OFFSET), cmd, 0U);
}

static void prv_clear(const struct pbl_can_pac55xx *c, uint32_t flags) {
  prv_mr_write(c, prv_read(c, CAN_MR_OFFSET), 0U, flags);
}

static void prv_imr_write(const struct pbl_can_pac55xx *c, uint32_t imr) {
  const struct pbl_can_pac55xx_state *state = c->state;

  prv_write(c, CAN_IMR_OFFSET,
            PBL_FIELD_PREP(CAN_IMR_MASK, imr >> 24) | PBL_FIELD_PREP(CAN_BTR0_MASK, state->btr0) |
                PBL_FIELD_PREP(CAN_BTR1_MASK, state->btr1));
}

// Receive errors repeat for as long as the bus is held dominant: once error passive, they say
// nothing new until a frame goes through
static void prv_bei_mask(const struct pbl_can_pac55xx *c, bool masked) {
  struct pbl_can_pac55xx_state *state = c->state;

  if (state->bei_masked == masked) {
    return;
  }

  state->bei_masked = masked;
  if (!masked) {
    prv_clear(c, CAN_ISR_BEI);
  }
  prv_imr_write(c, masked ? (IMR_ENABLES & ~CAN_ISR_BEI) : IMR_ENABLES);
}

static struct pbl_can_err_cnt prv_err_cnt(const struct pbl_can_pac55xx *c) {
  uint32_t ecc = prv_read(c, CAN_ECC_OFFSET);

  return (struct pbl_can_err_cnt){
    .tx = (uint8_t)PBL_FIELD_GET(CAN_TXERR_MASK, ecc),
    .rx = (uint8_t)PBL_FIELD_GET(CAN_RXERR_MASK, ecc),
  };
}

static enum pbl_can_bus_state prv_bus_state(uint32_t sr, struct pbl_can_err_cnt cnt) {
  if ((sr & CAN_SR_BS) != 0U) {
    return PBL_CAN_STATE_BUS_OFF;
  }
  if (cnt.tx > ERROR_PASSIVE_LIMIT || cnt.rx > ERROR_PASSIVE_LIMIT) {
    return PBL_CAN_STATE_ERROR_PASSIVE;
  }
  if ((sr & CAN_SR_ES) != 0U) {
    return PBL_CAN_STATE_ERROR_WARNING;
  }
  return PBL_CAN_STATE_ERROR_ACTIVE;
}

static void prv_tx_complete(const struct pbl_can_pac55xx *c, int status) {
  struct pbl_can_pac55xx_state *state = c->state;

  if (!state->tx_busy) {
    return;
  }

  state->tx_busy = false;
  pbl_can_tx_done(&c->can, state->tx_cb, state->tx_arg, status);
}

static bool prv_accept(const struct pbl_can_pac55xx_state *state,
                       const struct pbl_can_frame *frame) {
  if (state->filters_enabled == 0U) {
    return true;
  }

  for (uint32_t i = 0U; i < PBL_CAN_PAC55XX_NUM_FILTERS; i++) {
    const struct pbl_can_filter *f = &state->filters[i];

    if ((state->filters_enabled & PBL_BIT(i)) != 0U &&
        ((f->flags ^ frame->flags) & PBL_CAN_FRAME_IDE) == 0U &&
        ((f->id ^ frame->id) & f->mask) == 0U) {
      return true;
    }
  }

  return false;
}

// A frame takes its header and its data bytes in the FIFO, and leaves it when RI is cleared
static void prv_rx(const struct pbl_can_pac55xx *c) {
  while (PBL_FIELD_GET(CAN_RMC_MASK, prv_read(c, CAN_IMR_OFFSET)) != 0U) {
    uint32_t words[FRAME_MAX_WORDS];
    const uint8_t *bytes = (const uint8_t *)words;
    struct pbl_can_frame frame = {0};
    uint32_t header, nwords;
    uint8_t info;

    words[0] = prv_read(c, CAN_RXBUF);
    info = bytes[0];

    frame.len = (uint8_t)PBL_MIN(PBL_FIELD_GET(FRAME_INFO_DLC_MASK, info), PBL_CAN_MAX_LEN);
    if ((info & FRAME_INFO_RTR) != 0U) {
      frame.flags |= PBL_CAN_FRAME_RTR;
    }

    header = ((info & FRAME_INFO_FF) != 0U) ? FRAME_EXT_HEADER : FRAME_STD_HEADER;
    nwords =
        PBL_DIV_ROUND_UP(header + (((frame.flags & PBL_CAN_FRAME_RTR) != 0U) ? 0U : frame.len), 4U);
    for (uint32_t i = 1U; i < nwords; i++) {
      words[i] = prv_read(c, CAN_RXBUF);
    }

    if (header == FRAME_EXT_HEADER) {
      frame.flags |= PBL_CAN_FRAME_IDE;
      frame.id = ((uint32_t)bytes[1] << 21) | ((uint32_t)bytes[2] << 13) |
                 ((uint32_t)bytes[3] << 5) | ((uint32_t)bytes[4] >> 3);
    } else {
      frame.id = ((uint32_t)bytes[1] << 3) | ((uint32_t)bytes[2] >> 5);
    }

    if ((frame.flags & PBL_CAN_FRAME_RTR) == 0U) {
      for (uint32_t i = 0U; i < frame.len; i++) {
        frame.data[i] = bytes[header + i];
      }
    }

    prv_clear(c, CAN_ISR_RI);
    prv_bei_mask(c, false);

    if (prv_accept(c->state, &frame)) {
      pbl_can_receive(&c->can, &frame);
    }
  }
}

// Bus off sets RM, and clearing it starts the recovery: bus off until it is done
static void prv_update_state(const struct pbl_can_pac55xx *c) {
  struct pbl_can_pac55xx_state *state = c->state;
  uint32_t mr = prv_read(c, CAN_MR_OFFSET);
  struct pbl_can_err_cnt cnt = prv_err_cnt(c);
  enum pbl_can_bus_state bus_state = prv_bus_state(mr, cnt);

  if (bus_state == state->bus_state) {
    return;
  }

  state->bus_state = bus_state;

  if (bus_state == PBL_CAN_STATE_BUS_OFF) {
    prv_tx_complete(c, -ENETDOWN);
    if (!state->manual_recovery) {
      prv_mr_write(c, state->mr, 0U, 0U);
    }
    cnt = (struct pbl_can_err_cnt){.tx = UINT8_MAX};
  }

  pbl_can_report_state(&c->can, bus_state, cnt);
}

// A frame sent once fails on an error while sending it or on lost arbitration
static void prv_bus_error(const struct pbl_can_pac55xx *c) {
  struct pbl_can_pac55xx_state *state = c->state;
  uint32_t ecc = PBL_FIELD_GET(CAN_ECC_MASK, prv_read(c, CAN_ECC_OFFSET));

  if ((ecc & CAN_ECC_EDIR) == 0U) {
    if (state->tx_busy) {
      state->tx_failed = true;
    }
  } else if (prv_err_cnt(c).rx > ERROR_PASSIVE_LIMIT) {
    prv_bei_mask(c, true);
  }

  if ((ecc & CAN_ECC_BER) != 0U) {
    pbl_can_report_error(&c->can, PBL_CAN_ERROR_BIT);
  }
  if ((ecc & CAN_ECC_STFER) != 0U) {
    pbl_can_report_error(&c->can, PBL_CAN_ERROR_STUFF);
  }
  if ((ecc & CAN_ECC_FRMER) != 0U) {
    pbl_can_report_error(&c->can, PBL_CAN_ERROR_FORM);
  }
  if ((ecc & CAN_ECC_ACKER) != 0U) {
    pbl_can_report_error(&c->can, PBL_CAN_ERROR_ACK);
  }
  if ((ecc & CAN_ECC_CRCER) != 0U) {
    pbl_can_report_error(&c->can, PBL_CAN_ERROR_CRC);
  }
}

// The transmit buffer is released once the frame is sent, or given up as sent once
static void prv_tx_check(const struct pbl_can_pac55xx *c, uint32_t isr) {
  struct pbl_can_pac55xx_state *state = c->state;
  uint32_t mr = prv_read(c, CAN_MR_OFFSET);

  if (!state->tx_busy || (mr & CAN_SR_TBS) == 0U) {
    return;
  }

  // The frame may have gone out since the flags were read
  if ((mr & ~isr & CAN_ISR_TI) != 0U) {
    prv_mr_write(c, mr, 0U, CAN_ISR_TI);
    isr |= CAN_ISR_TI;
  }

  if (state->one_shot && state->tx_failed) {
    prv_tx_complete(c, -EIO);
  } else if ((isr & CAN_ISR_TI) != 0U) {
    prv_bei_mask(c, false);
    prv_tx_complete(c, 0);
  } else if (state->one_shot) {
    prv_tx_complete(c, -EIO);
  }
}

void pbl_can_pac55xx_irq_handler(const struct pbl_can_pac55xx *c) {
  uint32_t isr = prv_read(c, CAN_MR_OFFSET) & (CAN_ISR_MASK & ~CAN_ISR_RI);

  prv_clear(c, isr);

  if ((isr & CAN_ISR_DOI) != 0U) {
    pbl_can_report_error(&c->can, PBL_CAN_ERROR_RX_OVERRUN);
  }

  prv_rx(c);

  if ((isr & CAN_ISR_BEI) != 0U) {
    prv_bus_error(c);
  }
  if ((isr & CAN_ISR_ALI) != 0U) {
    if (c->state->tx_busy) {
      c->state->tx_failed = true;
    }
    pbl_can_report_error(&c->can, PBL_CAN_ERROR_ARBITRATION_LOST);
  }

  if ((isr & (CAN_ISR_TI | CAN_ISR_BEI | CAN_ISR_ALI)) != 0U) {
    prv_tx_check(c, isr);
  }

  if ((isr & (CAN_ISR_BEI | CAN_ISR_EPI | CAN_ISR_EWI)) != 0U) {
    prv_update_state(c);
  }
}

static int prv_init(const struct pbl_can *can) {
  const struct pbl_can_pac55xx *c = prv_c(can);
  int ret;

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

  prv_mr_write(c, CAN_MR_RM, 0U, CAN_ISR_MASK);
  prv_imr_write(c, 0U);

  pbl_irq_enable(c->irq);

  return 0;
}

static int prv_get_core_clock(const struct pbl_can *can, uint32_t *rate) {
  const struct pbl_can_pac55xx *c = prv_c(can);
  uint64_t rate_mhz;
  int ret;

  ret = pbl_clk_get_rate(&c->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  *rate = (uint32_t)(rate_mhz / 1000U / CLOCK_DIV);

  return 0;
}

static int prv_configure(const struct pbl_can *can, const struct pbl_can_timing *nominal,
                         const struct pbl_can_timing *data, uint32_t mode) {
  struct pbl_can_pac55xx_state *state = prv_c(can)->state;

  (void)data;

  state->btr0 = (uint8_t)(PBL_FIELD_PREP(CAN_BTR0_BRP_MASK, nominal->prescaler - 1U) |
                          PBL_FIELD_PREP(CAN_BTR0_SJW_MASK, nominal->sjw - 1U));
  state->btr1 = (uint8_t)(PBL_FIELD_PREP(CAN_BTR1_TSEG1_MASK, nominal->tseg1 - 1U) |
                          PBL_FIELD_PREP(CAN_BTR1_TSEG2_MASK, nominal->tseg2 - 1U));
  state->mr = CAN_MR_AFM;
  if ((mode & PBL_CAN_MODE_LISTEN_ONLY) != 0U) {
    state->mr |= CAN_MR_LOM;
  }
  state->one_shot = (mode & PBL_CAN_MODE_ONE_SHOT) != 0U;
  state->manual_recovery = (mode & PBL_CAN_MODE_MANUAL_RECOVERY) != 0U;

  return 0;
}

static int prv_set_filter(const struct pbl_can *can, uint8_t idx,
                          const struct pbl_can_filter *filter) {
  struct pbl_can_pac55xx_state *state = prv_c(can)->state;

  if (filter != nullptr) {
    state->filters[idx] = *filter;
    state->filters_enabled |= PBL_BIT(idx);
  } else {
    state->filters_enabled &= ~PBL_BIT(idx);
  }

  return 0;
}

// The timing, the filter and the listen only mode are written in reset mode only
static int prv_start(const struct pbl_can *can) {
  const struct pbl_can_pac55xx *c = prv_c(can);
  struct pbl_can_pac55xx_state *state = c->state;

  prv_mr_write(c, state->mr | CAN_MR_RM, 0U, CAN_ISR_MASK);
  prv_imr_write(c, 0U);
  prv_write(c, CAN_ACR, 0U);
  prv_write(c, CAN_AMR, UINT32_MAX);
  prv_write(c, CAN_ECC_OFFSET, 0U);

  state->tx_busy = false;
  state->bei_masked = false;
  state->bus_state = PBL_CAN_STATE_ERROR_ACTIVE;

  prv_mr_write(c, state->mr, 0U, 0U);
  prv_imr_write(c, IMR_ENABLES);

  return 0;
}

static void prv_stop(const struct pbl_can *can) {
  const struct pbl_can_pac55xx *c = prv_c(can);

  prv_imr_write(c, 0U);
  prv_mr_write(c, c->state->mr | CAN_MR_RM, 0U, CAN_ISR_MASK);

  prv_tx_complete(c, -ENETDOWN);
}

static int prv_send(const struct pbl_can *can, const struct pbl_can_frame *frame,
                    pbl_can_tx_callback_t cb, void *arg) {
  const struct pbl_can_pac55xx *c = prv_c(can);
  struct pbl_can_pac55xx_state *state = c->state;
  uint32_t mr = prv_read(c, CAN_MR_OFFSET);
  uint32_t words[FRAME_MAX_WORDS] = {0};
  uint8_t *bytes = (uint8_t *)words;
  uint32_t header, len = 0U;

  if ((mr & CAN_MR_RM) != 0U) {
    return -ENETDOWN;
  }

  if (state->tx_busy || (mr & CAN_SR_TBS) == 0U) {
    return -EBUSY;
  }

  bytes[0] = (uint8_t)PBL_FIELD_PREP(FRAME_INFO_DLC_MASK, frame->len);
  if ((frame->flags & PBL_CAN_FRAME_RTR) != 0U) {
    bytes[0] |= FRAME_INFO_RTR;
  } else {
    len = frame->len;
  }

  if ((frame->flags & PBL_CAN_FRAME_IDE) != 0U) {
    header = FRAME_EXT_HEADER;
    bytes[0] |= FRAME_INFO_FF;
    bytes[1] = (uint8_t)(frame->id >> 21);
    bytes[2] = (uint8_t)(frame->id >> 13);
    bytes[3] = (uint8_t)(frame->id >> 5);
    bytes[4] = (uint8_t)(frame->id << 3);
  } else {
    header = FRAME_STD_HEADER;
    bytes[1] = (uint8_t)(frame->id >> 3);
    bytes[2] = (uint8_t)(frame->id << 5);
  }

  for (uint32_t i = 0U; i < len; i++) {
    bytes[header + i] = frame->data[i];
  }

  for (uint32_t i = 0U; i < PBL_DIV_ROUND_UP(header + len, 4U); i++) {
    prv_write(c, CAN_TXBUF, words[i]);
  }

  state->tx_cb = cb;
  state->tx_arg = arg;
  state->tx_failed = false;
  state->tx_busy = true;

  prv_bei_mask(c, false);
  prv_mr_write(c, mr, CAN_CMR_TR | (state->one_shot ? CAN_CMR_AT : 0U), 0U);

  return 0;
}

// Reset mode drops the frame, sent or not: the controller rejoins after 11 recessive bits
static void prv_abort(const struct pbl_can *can, pbl_can_tx_callback_t cb, void *arg) {
  const struct pbl_can_pac55xx *c = prv_c(can);
  struct pbl_can_pac55xx_state *state = c->state;
  uint32_t isr;

  if (!state->tx_busy || state->tx_cb != cb || state->tx_arg != arg) {
    return;
  }

  prv_cmd(c, CAN_CMR_AT);
  isr = prv_read(c, CAN_MR_OFFSET);
  if ((isr & CAN_SR_TBS) != 0U) {
    prv_tx_complete(c, ((isr & CAN_ISR_TI) != 0U && !state->tx_failed) ? 0 : -ECANCELED);
    return;
  }

  prv_mr_write(c, state->mr | CAN_MR_RM, 0U, 0U);
  prv_mr_write(c, state->mr, 0U, 0U);
  prv_tx_complete(c, -ECANCELED);
}

static int prv_recover(const struct pbl_can *can) {
  const struct pbl_can_pac55xx *c = prv_c(can);

  if ((prv_read(c, CAN_MR_OFFSET) & CAN_MR_RM) != 0U) {
    prv_mr_write(c, c->state->mr, 0U, 0U);
  }

  return 0;
}

static int prv_get_state(const struct pbl_can *can, enum pbl_can_bus_state *state,
                         struct pbl_can_err_cnt *cnt) {
  const struct pbl_can_pac55xx *c = prv_c(can);

  *cnt = prv_err_cnt(c);
  *state = prv_bus_state(prv_read(c, CAN_MR_OFFSET), *cnt);
  if (*state == PBL_CAN_STATE_BUS_OFF) {
    *cnt = (struct pbl_can_err_cnt){.tx = UINT8_MAX};
  }

  return 0;
}

const struct pbl_can_ops pbl_can_pac55xx_ops = {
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

#include PBL_DT_INSTANCES(qorvo_pac55723_can)
