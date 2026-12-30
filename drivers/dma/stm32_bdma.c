/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/dma/stm32_bdma.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/stm32_bdma.h>
#include <hardware/stm32h7_dmamux.h>

// Priority in the channel configuration of the specifier, as for DMA1 and DMA2
#define CONFIG_PL_MASK PBL_GENMASK(17, 16)

// A channel stops once its current beat is done
#define DISABLE_TIMEOUT_US 1000U

// A channel of the DMAMUX: its channel controller, and the channel there
struct hw_chan {
  const struct pbl_dma_stm32_bdma_dmac *dmac;
  uint8_t n;
};

static const struct pbl_dma_stm32_bdma *prv_dma(const struct pbl_dma_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_dma_stm32_bdma, ctrl);
}

static struct hw_chan prv_hw(const struct pbl_dma_stm32_bdma *dma, uint8_t c) {
  const struct pbl_dma_stm32_bdma_dmac *dmac = dma->dmacs;

  while (c >= dmac->num_channels) {
    c -= dmac->num_channels;
    dmac++;
  }

  return (struct hw_chan){dmac, c};
}

static uintptr_t prv_ccr(struct hw_chan hw) {
  return hw.dmac->base + STM32_BDMA_CCR_OFFSET(hw.n);
}

static uint32_t prv_flags(struct hw_chan hw) {
  return (pbl_readl(hw.dmac->base + STM32_BDMA_ISR_OFFSET) >> BDMA_ISR_SHIFT(hw.n)) & BDMA_ISR_ALL;
}

static void prv_clear_flags(struct hw_chan hw, uint32_t flags) {
  pbl_writel(flags << BDMA_ISR_SHIFT(hw.n), hw.dmac->base + STM32_BDMA_IFCR_OFFSET);
}

// The channel a request is bound to, or -EINVAL
static int prv_chan(const struct pbl_dma_stm32_bdma *dma, uint8_t request) {
  for (uint8_t c = 0U; c < dma->num_channels; c++) {
    if (dma->chans[c].request == request) {
      return c;
    }
  }

  return -EINVAL;
}

static int prv_slave_config(const struct pbl_dma_controller *ctrl, const struct pbl_dma_chan *chan,
                            const struct pbl_dma_slave_config *cfg) {
  const struct pbl_dma_stm32_bdma *dma = prv_dma(ctrl);
  int c;

  if (cfg->src_maxburst > 1U || cfg->dst_maxburst > 1U) {
    return -EINVAL;
  }

  if (chan->request == 0U || chan->request >= dma->num_requests) {
    return -EINVAL;
  }

  pbl_irq_lock();

  c = prv_chan(dma, chan->request);
  if (c < 0) {
    c = prv_chan(dma, 0U);
  }
  if (c < 0) {
    pbl_irq_unlock();
    return -EBUSY;
  }

  if ((pbl_readl(prv_ccr(prv_hw(dma, c))) & BDMA_CCR_EN) != 0U) {
    pbl_irq_unlock();
    return -EBUSY;
  }

  dma->chans[c].request = chan->request;
  dma->chans[c].priority = (uint8_t)PBL_FIELD_GET(CONFIG_PL_MASK, chan->config);
  pbl_writel(PBL_FIELD_PREP(DMAMUX_CCR_DMAREQ_ID_MASK, chan->request),
             dma->mux + STM32H7_DMAMUX_CCR_OFFSET(c));

  pbl_irq_unlock();

  return 0;
}

static int prv_channel(const struct pbl_dma_controller *ctrl, const struct pbl_dma_chan *chan) {
  if (chan->request == 0U) {
    return -EINVAL;
  }

  return prv_chan(prv_dma(ctrl), chan->request);
}

static int prv_start(const struct pbl_dma_controller *ctrl, uint8_t c, void *buf, size_t len,
                     enum pbl_dma_dir dir, uint32_t irqs) {
  const struct pbl_dma_stm32_bdma *dma = prv_dma(ctrl);
  const struct pbl_dma_chan_state *state = &ctrl->chans[c];
  struct hw_chan hw = prv_hw(dma, c);
  uint32_t width;
  uint32_t ccr;
  uintptr_t par;

  if ((pbl_readl(prv_ccr(hw)) & BDMA_CCR_EN) != 0U) {
    return -EBUSY;
  }

  if (dir == PBL_DMA_DEV_TO_MEM) {
    width = state->cfg.src_addr_width;
    par = state->cfg.src_addr;
  } else {
    width = state->cfg.dst_addr_width;
    par = state->cfg.dst_addr;
  }

  if ((len % width) != 0U || len / width > BDMA_CNDTR_MASK) {
    return -EINVAL;
  }

  ccr = PBL_FIELD_PREP(BDMA_CCR_PL_MASK, dma->chans[c].priority) | BDMA_CCR_MINC |
        PBL_FIELD_PREP(BDMA_CCR_PSIZE_MASK, width >> 1) |
        PBL_FIELD_PREP(BDMA_CCR_MSIZE_MASK, width >> 1) |
        (dir == PBL_DMA_MEM_TO_DEV ? BDMA_CCR_DIR : 0U) | irqs;

  prv_clear_flags(hw, BDMA_ISR_ALL);
  pbl_writel(ccr, prv_ccr(hw));
  pbl_writel(len / width, hw.dmac->base + STM32_BDMA_CNDTR_OFFSET(hw.n));
  pbl_writel(par, hw.dmac->base + STM32_BDMA_CPAR_OFFSET(hw.n));
  pbl_writel((uintptr_t)buf, hw.dmac->base + STM32_BDMA_CM0AR_OFFSET(hw.n));

  if (irqs != 0U) {
    pbl_irq_clear_pending(hw.dmac->irqs[hw.n]);
    pbl_irq_enable(hw.dmac->irqs[hw.n]);
  }

  pbl_writel(ccr | BDMA_CCR_EN, prv_ccr(hw));

  return 0;
}

static int prv_prep_slave_single(const struct pbl_dma_controller *ctrl, uint8_t channel, void *buf,
                                 size_t len, enum pbl_dma_dir dir) {
  uint32_t irqs = 0U;

  if (ctrl->chans[channel].callback != nullptr) {
    irqs = BDMA_CCR_TCIE | BDMA_CCR_TEIE;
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
                   BDMA_CCR_CIRC | BDMA_CCR_HTIE | BDMA_CCR_TCIE | BDMA_CCR_TEIE);
}

static void prv_stop(struct hw_chan hw) {
  uintptr_t ccr = prv_ccr(hw);

  pbl_irq_disable(hw.dmac->irqs[hw.n]);
  pbl_modifyl(BDMA_CCR_EN | BDMA_CCR_TCIE | BDMA_CCR_HTIE | BDMA_CCR_TEIE, 0U, ccr);
  (void)PBL_POLL_BUSY_US((pbl_readl(ccr) & BDMA_CCR_EN) == 0U, 1U, DISABLE_TIMEOUT_US);
  prv_clear_flags(hw, BDMA_ISR_ALL);
}

static int prv_terminate(const struct pbl_dma_controller *ctrl, uint8_t c) {
  prv_stop(prv_hw(prv_dma(ctrl), c));

  return 0;
}

static int prv_tx_status(const struct pbl_dma_controller *ctrl, uint8_t c, size_t *residue) {
  struct hw_chan hw = prv_hw(prv_dma(ctrl), c);
  uint32_t ccr = pbl_readl(prv_ccr(hw));

  *residue = (size_t)(pbl_readl(hw.dmac->base + STM32_BDMA_CNDTR_OFFSET(hw.n)) & BDMA_CNDTR_MASK)
             << PBL_FIELD_GET(BDMA_CCR_PSIZE_MASK, ccr);

  return 0;
}

static void prv_handle(const struct pbl_dma_stm32_bdma *dma, uint8_t c) {
  const struct pbl_dma_controller *ctrl = &dma->ctrl;
  struct hw_chan hw = prv_hw(dma, c);
  uint32_t flags = prv_flags(hw);

  if ((flags & BDMA_ISR_TEIF) != 0U) {
    prv_stop(hw);
    pbl_dma_complete(ctrl, c, -EIO);
    return;
  }

  prv_clear_flags(hw, flags);

  if ((pbl_readl(prv_ccr(hw)) & BDMA_CCR_CIRC) != 0U) {
    if ((flags & BDMA_ISR_HTIF) != 0U) {
      pbl_dma_complete(ctrl, c, 0);
    }
    if ((flags & BDMA_ISR_TCIF) != 0U) {
      pbl_dma_complete(ctrl, c, 0);
    }
    return;
  }

  if ((flags & BDMA_ISR_TCIF) == 0U) {
    return;
  }

  prv_stop(hw);
  pbl_dma_complete(ctrl, c, 0);
}

void pbl_dma_stm32_bdma_irq_handler(const struct pbl_dma_stm32_bdma_irq *irq) {
  const struct pbl_dma_stm32_bdma *dma = irq->dma;

  for (uint8_t c = 0U; c < dma->num_channels; c++) {
    struct hw_chan hw = prv_hw(dma, c);

    if (hw.dmac->irqs[hw.n] == irq->irq) {
      prv_handle(dma, c);
    }
  }
}

int pbl_dma_stm32_bdma_init(const struct pbl_device *dev) {
  const struct pbl_dma_stm32_bdma *dma =
      PBL_CONTAINER_OF(dev, const struct pbl_dma_stm32_bdma, ctrl.dev);
  int ret;

  if (pbl_clk_is_connected(&dma->mux_clk)) {
    ret = pbl_clk_enable(&dma->mux_clk);
    if (ret < 0) {
      return ret;
    }
  }

  for (uint8_t n = 0U; n < dma->num_dmacs; n++) {
    ret = pbl_clk_enable(&dma->dmacs[n].clk);
    if (ret < 0) {
      return ret;
    }
  }

  return 0;
}

const struct pbl_dma_controller_ops pbl_dma_stm32_bdma_ops = {
  .channel = prv_channel,
  .slave_config = prv_slave_config,
  .prep_slave_single = prv_prep_slave_single,
  .prep_dma_cyclic = prv_prep_dma_cyclic,
  .terminate = prv_terminate,
  .tx_status = prv_tx_status,
};

#include PBL_DT_INSTANCES(st_stm32h7_dmamux_dma_st_stm32h7_bdma)
#include PBL_DT_INSTANCES(st_stm32h7_dmamux_dma_st_stm32g4_dma)
