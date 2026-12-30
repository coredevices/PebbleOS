/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "m_can_regs.h"

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/can/driver.h>
#include <pbl/drivers/can/m_can.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/reset.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

#define NUM_FILTERS PBL_CAN_M_CAN__NUM_FILTERS
#define NUM_TX      PBL_CAN_M_CAN__NUM_TX

// Longest wait for the core to enter or leave the initialization state, several bit times at the
// lowest bit rates
#define INIT_TIMEOUT_US 10000U

// Data rate past which the transmitter delay is compensated, and the longest offset
#define TDC_MIN_HZ 2500000U
#define TDCO_MAX   127U

#define IE_ENABLES                                                                          \
  (FDCAN_IR_RF0N | FDCAN_IR_RF0L | FDCAN_IR_TC | FDCAN_IR_TCF | FDCAN_IR_EP | FDCAN_IR_EW | \
   FDCAN_IR_BO | FDCAN_IR_PEA | FDCAN_IR_PED)

const struct pbl_can_timing_limits pbl_can_m_can_limits = {
  .tseg1_min = 2U,
  .tseg1_max = PBL_FIELD_GET(FDCAN_NBTP_NTSEG1_MASK, UINT32_MAX) + 1U,
  .tseg2_min = 1U,
  .tseg2_max = PBL_FIELD_GET(FDCAN_NBTP_NTSEG2_MASK, UINT32_MAX) + 1U,
  .sjw_max = PBL_FIELD_GET(FDCAN_NBTP_NSJW_MASK, UINT32_MAX) + 1U,
  .prescaler_min = 1U,
  .prescaler_max = PBL_FIELD_GET(FDCAN_NBTP_NBRP_MASK, UINT32_MAX) + 1U,
};

const struct pbl_can_timing_limits pbl_can_m_can_data_limits = {
  .tseg1_min = 1U,
  .tseg1_max = PBL_FIELD_GET(FDCAN_DBTP_DTSEG1_MASK, UINT32_MAX) + 1U,
  .tseg2_min = 1U,
  .tseg2_max = PBL_FIELD_GET(FDCAN_DBTP_DTSEG2_MASK, UINT32_MAX) + 1U,
  .sjw_max = PBL_FIELD_GET(FDCAN_DBTP_DSJW_MASK, UINT32_MAX) + 1U,
  .prescaler_min = 1U,
  .prescaler_max = PBL_FIELD_GET(FDCAN_DBTP_DBRP_MASK, UINT32_MAX) + 1U,
};

static const struct pbl_can_m_can *prv_m_can(const struct pbl_can *can) {
  return PBL_CONTAINER_OF(can, const struct pbl_can_m_can, can);
}

static inline uint32_t prv_read(const struct pbl_can_m_can *c, uint32_t offset) {
  return pbl_readl(c->base + offset);
}

static inline void prv_write(const struct pbl_can_m_can *c, uint32_t offset, uint32_t val) {
  pbl_writel(val, c->base + offset);
}

// The message RAM only takes word accesses
static inline uint32_t prv_mram_read(const struct pbl_can_m_can *c, uint32_t offset) {
  return pbl_readl(c->mram + offset);
}

static inline void prv_mram_write(const struct pbl_can_m_can *c, uint32_t offset, uint32_t val) {
  pbl_writel(val, c->mram + offset);
}

static int prv_wait_init(const struct pbl_can_m_can *c, bool init) {
  return PBL_POLL_BUSY_US(((prv_read(c, M_CAN_CCCR_OFFSET) & FDCAN_CCCR_INIT) != 0U) == init, 1U,
                          INIT_TIMEOUT_US);
}

// Enter the initialization state, with the configuration registers unlocked
static int prv_enter_init(const struct pbl_can_m_can *c) {
  int ret;

  pbl_modifyl(0U, FDCAN_CCCR_INIT, c->base + M_CAN_CCCR_OFFSET);
  ret = prv_wait_init(c, true);
  if (ret != 0) {
    return ret;
  }
  pbl_modifyl(0U, FDCAN_CCCR_CCE, c->base + M_CAN_CCCR_OFFSET);

  return 0;
}

static int prv_leave_init(const struct pbl_can_m_can *c) {
  pbl_modifyl(FDCAN_CCCR_INIT | FDCAN_CCCR_CCE, 0U, c->base + M_CAN_CCCR_OFFSET);

  return prv_wait_init(c, false);
}

static enum pbl_can_bus_state prv_bus_state(uint32_t psr) {
  if ((psr & FDCAN_PSR_BO) != 0U) {
    return PBL_CAN_STATE_BUS_OFF;
  }
  if ((psr & FDCAN_PSR_EP) != 0U) {
    return PBL_CAN_STATE_ERROR_PASSIVE;
  }
  if ((psr & FDCAN_PSR_EW) != 0U) {
    return PBL_CAN_STATE_ERROR_WARNING;
  }
  return PBL_CAN_STATE_ERROR_ACTIVE;
}

static struct pbl_can_err_cnt prv_err_cnt(const struct pbl_can_m_can *c) {
  uint32_t ecr = prv_read(c, M_CAN_ECR_OFFSET);

  return (struct pbl_can_err_cnt){
    .tx = (uint8_t)PBL_FIELD_GET(FDCAN_ECR_TEC_MASK, ecr),
    .rx = (uint8_t)PBL_FIELD_GET(FDCAN_ECR_REC_MASK, ecr),
  };
}

static void prv_tx_complete(const struct pbl_can_m_can *c, uint32_t idx, int status) {
  struct pbl_can_m_can_state *state = c->state;

  if ((state->tx_busy & PBL_BIT(idx)) == 0U) {
    return;
  }

  state->tx_busy &= ~PBL_BIT(idx);
  pbl_can_tx_done(&c->can, state->tx_cb[idx], state->tx_arg[idx], status);
}

static void prv_tx_complete_all(const struct pbl_can_m_can *c, int status) {
  for (uint32_t i = 0U; i < NUM_TX; i++) {
    prv_tx_complete(c, i, status);
  }
}

// A frame completes once sent, or once cancelled before being sent; one shot frames that failed
// count as cancelled
static void prv_tx_done(const struct pbl_can_m_can *c) {
  const uint32_t sent = prv_read(c, M_CAN_TXBTO_OFFSET);
  const uint32_t cancelled = prv_read(c, M_CAN_TXBCF_OFFSET);
  const bool one_shot = (c->state->cccr & FDCAN_CCCR_DAR) != 0U;

  for (uint32_t i = 0U; i < NUM_TX; i++) {
    if ((sent & PBL_BIT(i)) != 0U) {
      prv_tx_complete(c, i, 0);
    } else if ((cancelled & PBL_BIT(i)) != 0U) {
      prv_tx_complete(c, i, one_shot ? -EIO : -ECANCELED);
    }
  }
}

static void prv_rx(const struct pbl_can_m_can *c) {
  struct pbl_can_frame frame;
  uint32_t rxf0s;

  while (PBL_FIELD_GET(FDCAN_RXF0S_F0FL_MASK, (rxf0s = prv_read(c, M_CAN_RXF0S_OFFSET))) != 0U) {
    const uint32_t idx = PBL_FIELD_GET(FDCAN_RXF0S_F0GI_MASK, rxf0s);
    const uint32_t elem = FDCAN_MRAM_RF0_OFFSET + (idx * FDCAN_MRAM_ELEM_SIZE);
    const uint32_t r0 = prv_mram_read(c, elem);
    const uint32_t r1 = prv_mram_read(c, elem + 4U);

    frame.flags = 0U;
    if ((r0 & FDCAN_ELEM_XTD) != 0U) {
      frame.flags |= PBL_CAN_FRAME_IDE;
      frame.id = r0 & FDCAN_ELEM_ID_MASK;
    } else {
      frame.id = (r0 & FDCAN_ELEM_ID_MASK) >> FDCAN_ELEM_STD_ID_SHIFT;
    }
    if ((r0 & FDCAN_ELEM_RTR) != 0U) {
      frame.flags |= PBL_CAN_FRAME_RTR;
    }
    if ((r0 & FDCAN_ELEM_ESI) != 0U) {
      frame.flags |= PBL_CAN_FRAME_ESI;
    }
    if ((r1 & FDCAN_ELEM_FDF) != 0U) {
      frame.flags |= PBL_CAN_FRAME_FDF;
    }
    if ((r1 & FDCAN_ELEM_BRS) != 0U) {
      frame.flags |= PBL_CAN_FRAME_BRS;
    }

    frame.len = pbl_can_dlc_to_len((uint8_t)PBL_FIELD_GET(FDCAN_ELEM_DLC_MASK, r1));
    if ((frame.flags & PBL_CAN_FRAME_FDF) == 0U) {
      frame.len = PBL_MIN(frame.len, PBL_CAN_MAX_LEN);
    }

    if ((frame.flags & PBL_CAN_FRAME_RTR) == 0U) {
      for (uint32_t i = 0U; i < PBL_DIV_ROUND_UP(frame.len, 4U); i++) {
        frame.data32[i] = prv_mram_read(c, elem + 8U + (i * 4U));
      }
    }

    prv_write(c, M_CAN_RXF0A_OFFSET, idx);

    pbl_can_receive(&c->can, &frame);
  }
}

static void prv_report_lec(const struct pbl_can_m_can *c, uint32_t lec) {
  switch (lec) {
    case FDCAN_LEC_STUFF:
      pbl_can_report_error(&c->can, PBL_CAN_ERROR_STUFF);
      break;
    case FDCAN_LEC_FORM:
      pbl_can_report_error(&c->can, PBL_CAN_ERROR_FORM);
      break;
    case FDCAN_LEC_ACK:
      pbl_can_report_error(&c->can, PBL_CAN_ERROR_ACK);
      break;
    case FDCAN_LEC_BIT1:
    case FDCAN_LEC_BIT0:
      pbl_can_report_error(&c->can, PBL_CAN_ERROR_BIT);
      break;
    case FDCAN_LEC_CRC:
      pbl_can_report_error(&c->can, PBL_CAN_ERROR_CRC);
      break;
    default:
      break;
  }
}

static void prv_update_state(const struct pbl_can_m_can *c, uint32_t psr) {
  struct pbl_can_m_can_state *state = c->state;
  const enum pbl_can_bus_state bus_state = prv_bus_state(psr);

  if (bus_state == state->bus_state) {
    return;
  }

  state->bus_state = bus_state;

  // Bus off puts the core in the initialization state; leaving it starts the recovery, after
  // which the core rejoins the bus
  if (bus_state == PBL_CAN_STATE_BUS_OFF) {
    prv_write(c, M_CAN_TXBCR_OFFSET, state->tx_busy);
    prv_tx_complete_all(c, -ENETDOWN);
    if (!state->manual_recovery) {
      pbl_modifyl(FDCAN_CCCR_INIT, 0U, c->base + M_CAN_CCCR_OFFSET);
    }
  }

  pbl_can_report_state(&c->can, bus_state, prv_err_cnt(c));
}

void pbl_can_m_can_isr(const struct pbl_can_m_can *c) {
  // Nothing is enabled once stopped
  const uint32_t ir = prv_read(c, M_CAN_IR_OFFSET) & prv_read(c, M_CAN_IE_OFFSET);

  prv_write(c, M_CAN_IR_OFFSET, ir);

  if ((ir & FDCAN_IR_RF0L) != 0U) {
    pbl_can_report_error(&c->can, PBL_CAN_ERROR_RX_OVERRUN);
  }
  if ((ir & FDCAN_IR_RF0N) != 0U) {
    prv_rx(c);
  }

  // Reading PSR clears its error codes
  if ((ir & (FDCAN_IR_PEA | FDCAN_IR_PED | FDCAN_IR_EP | FDCAN_IR_EW | FDCAN_IR_BO)) != 0U) {
    const uint32_t psr = prv_read(c, M_CAN_PSR_OFFSET);

    if ((ir & FDCAN_IR_PEA) != 0U) {
      prv_report_lec(c, PBL_FIELD_GET(FDCAN_PSR_LEC_MASK, psr));
    }
    if ((ir & FDCAN_IR_PED) != 0U) {
      prv_report_lec(c, PBL_FIELD_GET(FDCAN_PSR_DLEC_MASK, psr));
    }
    if ((ir & (FDCAN_IR_EP | FDCAN_IR_EW | FDCAN_IR_BO)) != 0U) {
      prv_update_state(c, psr);
    }
  }

  if ((ir & (FDCAN_IR_TC | FDCAN_IR_TCF)) != 0U) {
    prv_tx_done(c);
  }
}

static int prv_init(const struct pbl_can *can) {
  const struct pbl_can_m_can *c = prv_m_can(can);
  int ret;

  ret = pbl_clk_enable(&c->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_reset_reset(&c->rst);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(&c->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  ret = prv_enter_init(c);
  if (ret != 0) {
    return ret;
  }

  for (uint32_t offset = 0U; offset < FDCAN_MRAM_SIZE; offset += 4U) {
    prv_mram_write(c, offset, 0U);
  }

  prv_write(c, M_CAN_ILS_OFFSET, 0U);
  prv_write(c, M_CAN_ILE_OFFSET, FDCAN_ILE_EINT0);
  prv_write(c, M_CAN_TXBTIE_OFFSET, PBL_GENMASK(NUM_TX - 1U, 0U));
  prv_write(c, M_CAN_TXBCIE_OFFSET, PBL_GENMASK(NUM_TX - 1U, 0U));

  pbl_irq_enable(c->irq);

  return 0;
}

static int prv_get_core_clock(const struct pbl_can *can, uint32_t *rate) {
  const struct pbl_can_m_can *c = prv_m_can(can);
  uint64_t rate_mhz;
  int ret;

  ret = pbl_clk_get_rate(&c->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  // CKDIV is left dividing by 1
  *rate = (uint32_t)(rate_mhz / 1000U);

  return 0;
}

static int prv_configure(const struct pbl_can *can, const struct pbl_can_timing *nominal,
                         const struct pbl_can_timing *data, uint32_t mode) {
  struct pbl_can_m_can_state *state = prv_m_can(can)->state;
  uint32_t clock_hz;
  uint32_t bit;
  int ret;

  state->nbtp = PBL_FIELD_PREP(FDCAN_NBTP_NTSEG2_MASK, nominal->tseg2 - 1U) |
                PBL_FIELD_PREP(FDCAN_NBTP_NTSEG1_MASK, nominal->tseg1 - 1U) |
                PBL_FIELD_PREP(FDCAN_NBTP_NBRP_MASK, nominal->prescaler - 1U) |
                PBL_FIELD_PREP(FDCAN_NBTP_NSJW_MASK, nominal->sjw - 1U);
  state->dbtp = 0U;
  state->tdcr = 0U;
  state->cccr = 0U;
  state->test = 0U;

  if (data != nullptr) {
    ret = prv_get_core_clock(can, &clock_hz);
    if (ret != 0) {
      return ret;
    }

    state->dbtp = PBL_FIELD_PREP(FDCAN_DBTP_DSJW_MASK, data->sjw - 1U) |
                  PBL_FIELD_PREP(FDCAN_DBTP_DTSEG2_MASK, data->tseg2 - 1U) |
                  PBL_FIELD_PREP(FDCAN_DBTP_DTSEG1_MASK, data->tseg1 - 1U) |
                  PBL_FIELD_PREP(FDCAN_DBTP_DBRP_MASK, data->prescaler - 1U);
    state->cccr |= FDCAN_CCCR_FDOE | FDCAN_CCCR_BRSE;

    // Past this rate the loop delay of a transceiver nears the sample point: the bits sent are
    // checked at the delay measured plus the offset of the sample point, in clock periods
    bit = (uint32_t)data->prescaler * (1U + data->tseg1 + data->tseg2);
    if (clock_hz / bit > TDC_MIN_HZ) {
      state->dbtp |= FDCAN_DBTP_TDC;
      state->tdcr = PBL_FIELD_PREP(
          FDCAN_TDCR_TDCO_MASK, PBL_MIN((uint32_t)data->prescaler * (1U + data->tseg1), TDCO_MAX));
    }
  }
  if ((mode & PBL_CAN_MODE_FD_NON_ISO) != 0U) {
    state->cccr |= FDCAN_CCCR_NISO;
  }
  // Internal loopback: the frames sent are received, the bus only sees recessive bits
  if ((mode & PBL_CAN_MODE_LOOPBACK) != 0U) {
    state->cccr |= FDCAN_CCCR_TEST | FDCAN_CCCR_MON;
    state->test = FDCAN_TEST_LBCK;
  }
  if ((mode & PBL_CAN_MODE_LISTEN_ONLY) != 0U) {
    state->cccr |= FDCAN_CCCR_MON;
  }
  if ((mode & PBL_CAN_MODE_ONE_SHOT) != 0U) {
    state->cccr |= FDCAN_CCCR_DAR;
  }
  state->manual_recovery = (mode & PBL_CAN_MODE_MANUAL_RECOVERY) != 0U;

  return 0;
}

static int prv_set_filter(const struct pbl_can *can, uint8_t idx,
                          const struct pbl_can_filter *filter) {
  struct pbl_can_m_can_state *state = prv_m_can(can)->state;

  if (filter != nullptr) {
    state->filters[idx] = *filter;
    state->filters_enabled |= PBL_BIT(idx);
  } else {
    state->filters_enabled &= ~PBL_BIT(idx);
  }

  return 0;
}

// Filter i goes to standard element i, or to extended element i; the other stays disabled
static void prv_write_filters(const struct pbl_can_m_can *c) {
  const struct pbl_can_m_can_state *state = c->state;
  const uint32_t anf =
      (state->filters_enabled != 0U) ? FDCAN_RXGFC_ANF_REJECT : FDCAN_RXGFC_ANF_FIFO0;

  for (uint32_t i = 0U; i < NUM_FILTERS; i++) {
    const struct pbl_can_filter *f = &state->filters[i];
    const uint32_t sfe = FDCAN_MRAM_FLS_OFFSET + (i * 4U);
    const uint32_t efe = FDCAN_MRAM_FLE_OFFSET + (i * 8U);
    uint32_t std = 0U, ext0 = 0U, ext1 = 0U;

    if ((state->filters_enabled & PBL_BIT(i)) != 0U) {
      if ((f->flags & PBL_CAN_FRAME_IDE) != 0U) {
        ext0 = PBL_FIELD_PREP(FDCAN_EFE_EFEC_MASK, FDCAN_FE_EC_FIFO0) |
               PBL_FIELD_PREP(FDCAN_EFE_EFID_MASK, f->id & f->mask);
        ext1 = PBL_FIELD_PREP(FDCAN_EFE_EFT_MASK, FDCAN_FE_T_CLASSIC) |
               PBL_FIELD_PREP(FDCAN_EFE_EFID_MASK, f->mask & PBL_CAN_EXT_ID_MASK);
      } else {
        std = PBL_FIELD_PREP(FDCAN_SFE_SFT_MASK, FDCAN_FE_T_CLASSIC) |
              PBL_FIELD_PREP(FDCAN_SFE_SFEC_MASK, FDCAN_FE_EC_FIFO0) |
              PBL_FIELD_PREP(FDCAN_SFE_SFID1_MASK, f->id & f->mask) |
              PBL_FIELD_PREP(FDCAN_SFE_SFID2_MASK, f->mask & PBL_CAN_STD_ID_MASK);
      }
    }

    prv_mram_write(c, sfe, std);
    prv_mram_write(c, efe, ext0);
    prv_mram_write(c, efe + 4U, ext1);
  }

  prv_write(c, M_CAN_RXGFC_OFFSET,
            PBL_FIELD_PREP(FDCAN_RXGFC_LSS_MASK, NUM_FILTERS) |
                PBL_FIELD_PREP(FDCAN_RXGFC_LSE_MASK, NUM_FILTERS) |
                PBL_FIELD_PREP(FDCAN_RXGFC_ANFS_MASK, anf) |
                PBL_FIELD_PREP(FDCAN_RXGFC_ANFE_MASK, anf));
}

static int prv_start(const struct pbl_can *can) {
  const struct pbl_can_m_can *c = prv_m_can(can);
  struct pbl_can_m_can_state *state = c->state;
  int ret;

  ret = prv_enter_init(c);
  if (ret != 0) {
    return ret;
  }

  pbl_modifyl(FDCAN_CCCR_TEST | FDCAN_CCCR_MON | FDCAN_CCCR_DAR | FDCAN_CCCR_FDOE |
                  FDCAN_CCCR_BRSE | FDCAN_CCCR_NISO,
              state->cccr, c->base + M_CAN_CCCR_OFFSET);
  prv_write(c, M_CAN_TEST_OFFSET, state->test);
  prv_write(c, M_CAN_NBTP_OFFSET, state->nbtp);
  prv_write(c, M_CAN_DBTP_OFFSET, state->dbtp);
  prv_write(c, M_CAN_TDCR_OFFSET, state->tdcr);
  prv_write(c, M_CAN_TXBC_OFFSET, 0U);
  prv_write_filters(c);

  state->bus_state = PBL_CAN_STATE_ERROR_ACTIVE;
  state->tx_busy = 0U;

  prv_write(c, M_CAN_IR_OFFSET, FDCAN_IR_ALL);
  prv_write(c, M_CAN_IE_OFFSET, IE_ENABLES);

  return prv_leave_init(c);
}

static void prv_stop(const struct pbl_can *can) {
  const struct pbl_can_m_can *c = prv_m_can(can);

  prv_write(c, M_CAN_IE_OFFSET, 0U);
  (void)prv_enter_init(c);
  prv_tx_complete_all(c, -ENETDOWN);
}

static int prv_send(const struct pbl_can *can, const struct pbl_can_frame *frame,
                    pbl_can_tx_callback_t cb, void *arg) {
  const struct pbl_can_m_can *c = prv_m_can(can);
  struct pbl_can_m_can_state *state = c->state;
  uint32_t txfqs, idx, elem, t0, t1, words = 0U;

  if ((prv_read(c, M_CAN_CCCR_OFFSET) & FDCAN_CCCR_INIT) != 0U) {
    return -ENETDOWN;
  }

  txfqs = prv_read(c, M_CAN_TXFQS_OFFSET);
  idx = PBL_FIELD_GET(FDCAN_TXFQS_TFQPI_MASK, txfqs);
  if ((txfqs & FDCAN_TXFQS_TFQF) != 0U || (state->tx_busy & PBL_BIT(idx)) != 0U) {
    return -EBUSY;
  }

  if ((frame->flags & PBL_CAN_FRAME_IDE) != 0U) {
    t0 = FDCAN_ELEM_XTD | (frame->id & PBL_CAN_EXT_ID_MASK);
  } else {
    t0 = (frame->id & PBL_CAN_STD_ID_MASK) << FDCAN_ELEM_STD_ID_SHIFT;
  }
  t1 = PBL_FIELD_PREP(FDCAN_ELEM_DLC_MASK, pbl_can_len_to_dlc(frame->len));
  if ((frame->flags & PBL_CAN_FRAME_FDF) != 0U) {
    t1 |= FDCAN_ELEM_FDF;
  }
  if ((frame->flags & PBL_CAN_FRAME_BRS) != 0U) {
    t1 |= FDCAN_ELEM_BRS;
  }
  if ((frame->flags & PBL_CAN_FRAME_RTR) != 0U) {
    t0 |= FDCAN_ELEM_RTR;
  } else {
    words = PBL_DIV_ROUND_UP(frame->len, 4U);
  }

  elem = FDCAN_MRAM_TFQ_OFFSET + (idx * FDCAN_MRAM_ELEM_SIZE);
  prv_mram_write(c, elem, t0);
  prv_mram_write(c, elem + 4U, t1);
  for (uint32_t i = 0U; i < words; i++) {
    prv_mram_write(c, elem + 8U + (i * 4U), frame->data32[i]);
  }

  // The interrupt completes the other frames meanwhile
  pbl_irq_lock();
  state->tx_cb[idx] = cb;
  state->tx_arg[idx] = arg;
  state->tx_busy |= PBL_BIT(idx);
  prv_write(c, M_CAN_TXBAR_OFFSET, PBL_BIT(idx));
  pbl_irq_unlock();

  return 0;
}

static void prv_abort(const struct pbl_can *can) {
  const struct pbl_can_m_can *c = prv_m_can(can);

  pbl_irq_lock();
  prv_write(c, M_CAN_TXBCR_OFFSET, c->state->tx_busy);
  pbl_irq_unlock();
}

static int prv_recover(const struct pbl_can *can) {
  const struct pbl_can_m_can *c = prv_m_can(can);

  pbl_modifyl(FDCAN_CCCR_INIT, 0U, c->base + M_CAN_CCCR_OFFSET);

  return 0;
}

static int prv_get_state(const struct pbl_can *can, enum pbl_can_bus_state *state,
                         struct pbl_can_err_cnt *cnt) {
  const struct pbl_can_m_can *c = prv_m_can(can);
  // Reading PSR clears its error codes, which the interrupt would then miss
  const uint32_t psr = prv_read(c, M_CAN_PSR_OFFSET);

  prv_report_lec(c, PBL_FIELD_GET(FDCAN_PSR_LEC_MASK, psr));
  prv_report_lec(c, PBL_FIELD_GET(FDCAN_PSR_DLEC_MASK, psr));

  *state = prv_bus_state(psr);
  *cnt = prv_err_cnt(c);

  return 0;
}

const struct pbl_can_ops pbl_can_m_can_ops = {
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

#include PBL_DT_INSTANCES(st_stm32l5_fdcan)
