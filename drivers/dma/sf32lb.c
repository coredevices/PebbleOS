/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/dma/sf32lb.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/sf32lb52_dmac.h>

#define MAX_REQUEST 0x3fU

// What the peripheral side sets up and every transfer keeps
#define CCR_CONFIG_MASK                                                               \
  (DMAC_CCR_PL_MASK | DMAC_CCR_PINC | GPDMA_CCR_DBURST_MASK | GPDMA_CCR_SBURST_MASK | \
   GPDMA_CCR_DFIX | GPDMA_CCR_SFIX)

static_assert(PBL_DMA_SF32LB_NUM_CHANNELS == SF32LB52_DMAC_NUM_CHANNELS);

static const struct pbl_dma_sf32lb *prv_dmac(const struct pbl_dma_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_dma_sf32lb, ctrl);
}

static inline uint32_t prv_getreg(const struct pbl_dma_controller *ctrl, uint32_t offset) {
  return pbl_readl(prv_dmac(ctrl)->base + offset);
}

static inline void prv_putreg(const struct pbl_dma_controller *ctrl, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, prv_dmac(ctrl)->base + offset);
}

static uint32_t prv_bus_addr(const struct pbl_dma_controller *ctrl, uintptr_t addr) {
  return (uint32_t)pbl_dma_window_addr(&prv_dmac(ctrl)->window, addr);
}

// Bursts of 4, 8 or 16 transfers, as the CCR field of either side takes them
static int prv_burst(uint32_t transfers, uint32_t *field) {
  switch (transfers) {
    case 4U:
      *field = GPDMA_CCR_BURST_4;
      return 0;
    case 8U:
      *field = GPDMA_CCR_BURST_8;
      return 0;
    case 16U:
      *field = GPDMA_CCR_BURST_16;
      return 0;
    default:
      return -EINVAL;
  }
}

static uint32_t prv_max_count(const struct pbl_dma_controller *ctrl) {
  return prv_dmac(ctrl)->gpdma ? GPDMA_CNDTR_NDT_MASK : DMAC_CNDTR_NDT_MASK;
}

// The peripheral side is read or written at one address through a burst, which the vendor runs
// with the peripheral address incrementing. The memory side fills or drains the FIFO 16
// transfers at a time.
static int prv_burst_ccr(const struct pbl_dma_controller *ctrl, uint8_t channel,
                         const struct pbl_dma_slave_config *cfg, uint32_t *ccr) {
  uint32_t field;
  int ret;

  if (cfg->src_maxburst <= 1U && cfg->dst_maxburst <= 1U) {
    return 0;
  }

  if (!prv_dmac(ctrl)->gpdma || channel >= GPDMA_NUM_FIFO_CHANNELS ||
      (cfg->src_maxburst > 1U && cfg->dst_maxburst > 1U)) {
    return -EINVAL;
  }

  if (cfg->src_maxburst > 1U) {
    ret = prv_burst(cfg->src_maxburst, &field);
    if (ret != 0) {
      return ret;
    }
    *ccr |= DMAC_CCR_PINC | GPDMA_CCR_SFIX | PBL_FIELD_PREP(GPDMA_CCR_SBURST_MASK, field) |
            PBL_FIELD_PREP(GPDMA_CCR_DBURST_MASK, GPDMA_CCR_BURST_16);
  } else {
    ret = prv_burst(cfg->dst_maxburst, &field);
    if (ret != 0) {
      return ret;
    }
    *ccr |= DMAC_CCR_PINC | GPDMA_CCR_DFIX | PBL_FIELD_PREP(GPDMA_CCR_DBURST_MASK, field) |
            PBL_FIELD_PREP(GPDMA_CCR_SBURST_MASK, GPDMA_CCR_BURST_16);
  }

  return 0;
}

static int prv_slave_config(const struct pbl_dma_controller *ctrl, const struct pbl_dma_chan *chan,
                            const struct pbl_dma_slave_config *cfg) {
  uint8_t channel = chan->channel;
  uint32_t ccr;
  int ret;

  if ((prv_getreg(ctrl, SF32LB52_DMAC_CCR_OFFSET(channel)) & DMAC_CCR_EN) != 0U) {
    return -EBUSY;
  }

  if (chan->request > MAX_REQUEST || (chan->config & ~SF32LB_DMA_PL_MSK) != 0U) {
    return -EINVAL;
  }

  ccr = PBL_FIELD_PREP(DMAC_CCR_PL_MASK, chan->config & SF32LB_DMA_PL_MSK);
  ret = prv_burst_ccr(ctrl, channel, cfg, &ccr);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(ctrl, SF32LB52_DMAC_CCR_OFFSET(channel), ccr);
  if (!prv_dmac(ctrl)->gpdma) {
    prv_putreg(ctrl, SF32LB52_DMAC_CBSR_OFFSET(channel), 0U);
  }
  pbl_modifyl(DMAC_CSELR_CS_MASK(channel), (uint32_t)chan->request << DMAC_CSELR_CS_POS(channel),
              prv_dmac(ctrl)->base + SF32LB52_DMAC_CSELR_OFFSET(channel));

  return 0;
}

static int prv_start(const struct pbl_dma_controller *ctrl, uint8_t channel, void *buf, size_t len,
                     enum pbl_dma_dir dir, uint32_t irqs) {
  const struct pbl_dma_chan_state *state = &ctrl->chans[channel];
  const uintptr_t boundary = prv_dmac(ctrl)->boundary;
  uint32_t ccr = prv_getreg(ctrl, SF32LB52_DMAC_CCR_OFFSET(channel));
  uint32_t width;
  uint32_t burst;
  uintptr_t par;

  if ((ccr & DMAC_CCR_EN) != 0U) {
    return -EBUSY;
  }

  if (dir == PBL_DMA_DEV_TO_MEM) {
    width = state->cfg.src_addr_width;
    burst = state->cfg.src_maxburst;
    par = state->cfg.src_addr;
  } else {
    width = state->cfg.dst_addr_width;
    burst = state->cfg.dst_maxburst;
    par = state->cfg.dst_addr;
  }

  if ((len % width) != 0U || len / width > prv_max_count(ctrl)) {
    return -EINVAL;
  }

  if (boundary != 0U && len != 0U &&
      ((uintptr_t)buf & ~(boundary - 1U)) != (((uintptr_t)buf + len - 1U) & ~(boundary - 1U))) {
    return -EINVAL;
  }

  // The peripheral only requests whole bursts
  if (burst > 1U && ((len / width) % burst) != 0U) {
    return -EINVAL;
  }

  ccr &= CCR_CONFIG_MASK;
  ccr |= PBL_FIELD_PREP(DMAC_CCR_PSIZE_MASK, width >> 1) |
         PBL_FIELD_PREP(DMAC_CCR_MSIZE_MASK, width >> 1) | DMAC_CCR_MINC | irqs;
  if (dir == PBL_DMA_MEM_TO_DEV) {
    ccr |= DMAC_CCR_DIR;
  }

  prv_putreg(ctrl, SF32LB52_DMAC_CCR_OFFSET(channel), ccr);
  prv_putreg(ctrl, SF32LB52_DMAC_CNDTR_OFFSET(channel), len / width);
  prv_putreg(ctrl, SF32LB52_DMAC_CPAR_OFFSET(channel), par);
  prv_putreg(ctrl, SF32LB52_DMAC_CM0AR_OFFSET(channel), prv_bus_addr(ctrl, (uintptr_t)buf));
  prv_putreg(ctrl, SF32LB52_DMAC_IFCR_OFFSET, DMAC_ISR_ALL(channel));
  prv_putreg(ctrl, SF32LB52_DMAC_CCR_OFFSET(channel), ccr | DMAC_CCR_EN);

  if (irqs != 0U) {
    pbl_irq_clear_pending(prv_dmac(ctrl)->irqs[channel]);
    pbl_irq_enable(prv_dmac(ctrl)->irqs[channel]);
  }

  return 0;
}

static int prv_prep_slave_single(const struct pbl_dma_controller *ctrl, uint8_t channel, void *buf,
                                 size_t len, enum pbl_dma_dir dir) {
  uint32_t irqs = 0U;

  if (ctrl->chans[channel].callback != nullptr) {
    irqs = DMAC_CCR_TCIE | DMAC_CCR_TEIE;
  }

  return prv_start(ctrl, channel, buf, len, dir, irqs);
}

// The half and full transfer interrupts end the two periods of the ring
static int prv_prep_dma_cyclic(const struct pbl_dma_controller *ctrl, uint8_t channel, void *buf,
                               size_t buf_len, size_t period_len, enum pbl_dma_dir dir) {
  if (buf_len != 2U * period_len) {
    return -EINVAL;
  }

  return prv_start(ctrl, channel, buf, buf_len, dir,
                   DMAC_CCR_CIRC | DMAC_CCR_HTIE | DMAC_CCR_TCIE | DMAC_CCR_TEIE);
}

static int prv_terminate(const struct pbl_dma_controller *ctrl, uint8_t channel) {
  uint32_t ccr;

  pbl_irq_disable(prv_dmac(ctrl)->irqs[channel]);
  ccr = prv_getreg(ctrl, SF32LB52_DMAC_CCR_OFFSET(channel));

  prv_putreg(ctrl, SF32LB52_DMAC_CCR_OFFSET(channel),
             ccr & ~(DMAC_CCR_EN | DMAC_CCR_TCIE | DMAC_CCR_HTIE | DMAC_CCR_TEIE));
  prv_putreg(ctrl, SF32LB52_DMAC_IFCR_OFFSET, DMAC_ISR_ALL(channel));

  return 0;
}

static int prv_tx_status(const struct pbl_dma_controller *ctrl, uint8_t channel, size_t *residue) {
  uint32_t ccr = prv_getreg(ctrl, SF32LB52_DMAC_CCR_OFFSET(channel));
  uint32_t count = prv_getreg(ctrl, SF32LB52_DMAC_CNDTR_OFFSET(channel)) & prv_max_count(ctrl);

  *residue = (size_t)count << PBL_FIELD_GET(DMAC_CCR_PSIZE_MASK, ccr);

  return 0;
}

void pbl_dma_sf32lb_irq_handler(const struct pbl_dma_sf32lb_chan_irq *irq) {
  const struct pbl_dma_controller *ctrl = &irq->dmac->ctrl;
  uint8_t channel = irq->channel;
  uint32_t isr = prv_getreg(ctrl, SF32LB52_DMAC_ISR_OFFSET);

  if ((isr & DMAC_ISR_TEIF(channel)) != 0U) {
    (void)prv_terminate(ctrl, channel);
    pbl_dma_complete(ctrl, channel, -EIO);
    return;
  }

  if ((prv_getreg(ctrl, SF32LB52_DMAC_CCR_OFFSET(channel)) & DMAC_CCR_CIRC) != 0U) {
    prv_putreg(ctrl, SF32LB52_DMAC_IFCR_OFFSET, isr & DMAC_ISR_ALL(channel));
    if ((isr & DMAC_ISR_HTIF(channel)) != 0U) {
      pbl_dma_complete(ctrl, channel, 0);
    }
    if ((isr & DMAC_ISR_TCIF(channel)) != 0U) {
      pbl_dma_complete(ctrl, channel, 0);
    }
    return;
  }

  if ((isr & DMAC_ISR_TCIF(channel)) == 0U) {
    return;
  }

  prv_putreg(ctrl, SF32LB52_DMAC_IFCR_OFFSET, DMAC_ISR_ALL(channel));
  (void)prv_terminate(ctrl, channel);

  pbl_dma_complete(ctrl, channel, 0);
}

int pbl_dma_sf32lb_init(const struct pbl_device *dev) {
  const struct pbl_dma_sf32lb *dmac = PBL_CONTAINER_OF(dev, const struct pbl_dma_sf32lb, ctrl.dev);

  return pbl_clk_enable(&dmac->clk);
}

const struct pbl_dma_controller_ops pbl_dma_sf32lb_ops = {
  .slave_config = prv_slave_config,
  .prep_slave_single = prv_prep_slave_single,
  .prep_dma_cyclic = prv_prep_dma_cyclic,
  .terminate = prv_terminate,
  .tx_status = prv_tx_status,
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_dmac)
#include PBL_DT_INSTANCES(sifli_sf32lb57_gpdma)
#include PBL_DT_INSTANCES(sifli_sf32lb58_dmac)
