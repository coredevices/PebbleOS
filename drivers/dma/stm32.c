/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/dma/stm32.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/stm32_dma.h>

// A stream stops once its current beat is done
#define DISABLE_TIMEOUT_US 1000U

// Bits slave_config sets, kept by the transfers
#define SCR_CHAN_BITS (DMA_SCR_CHSEL_MASK | DMA_SCR_PL_MASK)

static const struct pbl_dma_stm32 *prv_dmac(const struct pbl_dma_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_dma_stm32, ctrl);
}

// The flags of a stream are in the low or high register, at 0, 6, 16 or 22
static uint32_t prv_flag_shift(uint8_t stream) {
  static const uint8_t s_shifts[] = {0U, 6U, 16U, 22U};

  return s_shifts[stream % 4U];
}

static uint32_t prv_flags(const struct pbl_dma_stm32 *dmac, uint8_t stream) {
  uint32_t offset = stream < 4U ? STM32_DMA_LISR_OFFSET : STM32_DMA_HISR_OFFSET;

  return (pbl_readl(dmac->base + offset) >> prv_flag_shift(stream)) & DMA_ISR_ALL;
}

static void prv_clear_flags(const struct pbl_dma_stm32 *dmac, uint8_t stream, uint32_t flags) {
  uint32_t offset = stream < 4U ? STM32_DMA_LIFCR_OFFSET : STM32_DMA_HIFCR_OFFSET;

  pbl_writel(flags << prv_flag_shift(stream), dmac->base + offset);
}

static int prv_slave_config(const struct pbl_dma_controller *ctrl, const struct pbl_dma_chan *chan,
                            const struct pbl_dma_slave_config *cfg) {
  const struct pbl_dma_stm32 *dmac = prv_dmac(ctrl);
  uintptr_t scr = dmac->base + STM32_DMA_SCR_OFFSET(chan->channel);

  if (cfg->src_maxburst > 1U || cfg->dst_maxburst > 1U) {
    return -EINVAL;
  }

  if (chan->request > PBL_FIELD_GET(DMA_SCR_CHSEL_MASK, DMA_SCR_CHSEL_MASK)) {
    return -EINVAL;
  }

  if ((pbl_readl(scr) & DMA_SCR_EN) != 0U) {
    return -EBUSY;
  }

  pbl_writel(PBL_FIELD_PREP(DMA_SCR_CHSEL_MASK, chan->request) | (chan->config & DMA_SCR_PL_MASK),
             scr);

  return 0;
}

static int prv_start(const struct pbl_dma_controller *ctrl, uint8_t stream, void *buf, size_t len,
                     enum pbl_dma_dir dir, uint32_t irqs) {
  const struct pbl_dma_stm32 *dmac = prv_dmac(ctrl);
  const struct pbl_dma_chan_state *state = &ctrl->chans[stream];
  uintptr_t scr_addr = dmac->base + STM32_DMA_SCR_OFFSET(stream);
  uint32_t width;
  uint32_t scr;
  uintptr_t par;

  scr = pbl_readl(scr_addr);
  if ((scr & DMA_SCR_EN) != 0U) {
    return -EBUSY;
  }

  if (dir == PBL_DMA_DEV_TO_MEM) {
    width = state->cfg.src_addr_width;
    par = state->cfg.src_addr;
  } else {
    width = state->cfg.dst_addr_width;
    par = state->cfg.dst_addr;
  }

  if ((len % width) != 0U || len / width > DMA_SNDTR_MASK) {
    return -EINVAL;
  }

  scr = (scr & SCR_CHAN_BITS) | DMA_SCR_MINC | PBL_FIELD_PREP(DMA_SCR_PSIZE_MASK, width >> 1) |
        PBL_FIELD_PREP(DMA_SCR_MSIZE_MASK, width >> 1) |
        PBL_FIELD_PREP(DMA_SCR_DIR_MASK,
                       dir == PBL_DMA_MEM_TO_DEV ? DMA_SCR_DIR_M2P : DMA_SCR_DIR_P2M) |
        irqs;

  prv_clear_flags(dmac, stream, DMA_ISR_ALL);
  pbl_writel(scr, scr_addr);
  pbl_writel(len / width, dmac->base + STM32_DMA_SNDTR_OFFSET(stream));
  pbl_writel(par, dmac->base + STM32_DMA_SPAR_OFFSET(stream));
  pbl_writel((uintptr_t)buf, dmac->base + STM32_DMA_SM0AR_OFFSET(stream));

  if (irqs != 0U) {
    pbl_irq_clear_pending(dmac->irqs[stream]);
    pbl_irq_enable(dmac->irqs[stream]);
  }

  pbl_writel(scr | DMA_SCR_EN, scr_addr);

  return 0;
}

static int prv_prep_slave_single(const struct pbl_dma_controller *ctrl, uint8_t channel, void *buf,
                                 size_t len, enum pbl_dma_dir dir) {
  uint32_t irqs = 0U;

  if (ctrl->chans[channel].callback != nullptr) {
    irqs = DMA_SCR_TCIE | DMA_SCR_TEIE;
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
                   DMA_SCR_CIRC | DMA_SCR_HTIE | DMA_SCR_TCIE | DMA_SCR_TEIE);
}

static void prv_stop(const struct pbl_dma_stm32 *dmac, uint8_t stream) {
  uintptr_t scr = dmac->base + STM32_DMA_SCR_OFFSET(stream);

  pbl_irq_disable(dmac->irqs[stream]);
  pbl_modifyl(DMA_SCR_EN | DMA_SCR_TCIE | DMA_SCR_HTIE | DMA_SCR_TEIE | DMA_SCR_DMEIE, 0U, scr);
  (void)PBL_POLL_BUSY_US((pbl_readl(scr) & DMA_SCR_EN) == 0U, 1U, DISABLE_TIMEOUT_US);
  prv_clear_flags(dmac, stream, DMA_ISR_ALL);
}

static int prv_terminate(const struct pbl_dma_controller *ctrl, uint8_t stream) {
  prv_stop(prv_dmac(ctrl), stream);

  return 0;
}

static int prv_tx_status(const struct pbl_dma_controller *ctrl, uint8_t stream, size_t *residue) {
  const struct pbl_dma_stm32 *dmac = prv_dmac(ctrl);
  uint32_t scr = pbl_readl(dmac->base + STM32_DMA_SCR_OFFSET(stream));

  *residue = (size_t)(pbl_readl(dmac->base + STM32_DMA_SNDTR_OFFSET(stream)) & DMA_SNDTR_MASK)
             << PBL_FIELD_GET(DMA_SCR_PSIZE_MASK, scr);

  return 0;
}

void pbl_dma_stm32_irq_handler(const struct pbl_dma_stm32_stream_irq *irq) {
  const struct pbl_dma_stm32 *dmac = irq->dmac;
  const struct pbl_dma_controller *ctrl = &dmac->ctrl;
  uint8_t stream = irq->stream;
  uint32_t flags = prv_flags(dmac, stream);

  if ((flags & DMA_ISR_TEIF) != 0U) {
    prv_stop(dmac, stream);
    pbl_dma_complete(ctrl, stream, -EIO);
    return;
  }

  prv_clear_flags(dmac, stream, flags);

  if ((pbl_readl(dmac->base + STM32_DMA_SCR_OFFSET(stream)) & DMA_SCR_CIRC) != 0U) {
    if ((flags & DMA_ISR_HTIF) != 0U) {
      pbl_dma_complete(ctrl, stream, 0);
    }
    if ((flags & DMA_ISR_TCIF) != 0U) {
      pbl_dma_complete(ctrl, stream, 0);
    }
    return;
  }

  if ((flags & DMA_ISR_TCIF) == 0U) {
    return;
  }

  prv_stop(dmac, stream);
  pbl_dma_complete(ctrl, stream, 0);
}

int pbl_dma_stm32_init(const struct pbl_device *dev) {
  const struct pbl_dma_stm32 *dmac = PBL_CONTAINER_OF(dev, const struct pbl_dma_stm32, ctrl.dev);

  return pbl_clk_enable(&dmac->clk);
}

const struct pbl_dma_controller_ops pbl_dma_stm32_ops = {
  .slave_config = prv_slave_config,
  .prep_slave_single = prv_prep_slave_single,
  .prep_dma_cyclic = prv_prep_dma_cyclic,
  .terminate = prv_terminate,
  .tx_status = prv_tx_status,
};

#include PBL_DT_INSTANCES(st_stm32_dma)
