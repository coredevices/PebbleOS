/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/dma/rp2350.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/rp2350_dma.h>

#define MAX_REQUEST         0x3fU
#define RESERVED_DREQ_FIRST 55U
#define RESERVED_DREQ_LAST  58U
#define RING_MIN_BYTES      2U
#define RING_MAX_BYTES      32768U
#define ABORT_TIMEOUT_US    10000U
#define DMA_CFG_MASK        ((uint32_t)(RP2350_DMA_PRIO_HIGH | RP2350_DMA_BSWAP))

static const struct pbl_dma_rp2350 *prv_dmac(const struct pbl_dma_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_dma_rp2350, ctrl);
}

static inline uint32_t prv_getreg(const struct pbl_dma_controller *ctrl, uint32_t offset) {
  return pbl_readl(prv_dmac(ctrl)->base + offset);
}

static inline void prv_putreg(const struct pbl_dma_controller *ctrl, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, prv_dmac(ctrl)->base + offset);
}

int pbl_dma_rp2350_init(const struct pbl_device *dev) {
  const struct pbl_dma_controller *ctrl =
      PBL_CONTAINER_OF(dev, const struct pbl_dma_controller, dev);
  const struct pbl_dma_rp2350 *dma = prv_dmac(ctrl);
  int ret;

  ret = pbl_reset_reset(&dma->rst);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(ctrl, RP2350_DMA_INTE0_OFFSET, 0U);
  prv_putreg(ctrl, RP2350_DMA_INTS0_OFFSET, (uint32_t)PBL_GENMASK(ctrl->num_channels - 1U, 0U));

  pbl_irq_enable(dma->irq);

  return 0;
}

static int prv_slave_config(const struct pbl_dma_controller *ctrl, const struct pbl_dma_chan *chan,
                            const struct pbl_dma_slave_config *cfg) {
  uint8_t channel = chan->channel;
  uint32_t ctrl_val;

  if ((prv_getreg(ctrl, RP2350_DMA_CH_AL1_CTRL_OFFSET(channel)) & RP2350_DMA_CTRL_BUSY) != 0U) {
    return -EBUSY;
  }

  if (cfg->src_maxburst > 1U || cfg->dst_maxburst > 1U) {
    return -EINVAL;
  }

  if (chan->request > MAX_REQUEST ||
      (chan->request >= RESERVED_DREQ_FIRST && chan->request <= RESERVED_DREQ_LAST) ||
      (chan->config & ~DMA_CFG_MASK) != 0U) {
    return -EINVAL;
  }

  ctrl_val = PBL_FIELD_PREP(RP2350_DMA_CTRL_CHAIN_TO_MASK, channel) |
             PBL_FIELD_PREP(RP2350_DMA_CTRL_TREQ_SEL_MASK, chan->request);
  if ((chan->config & RP2350_DMA_PRIO_HIGH) != 0U) {
    ctrl_val |= RP2350_DMA_CTRL_HIGH_PRIORITY;
  }
  if ((chan->config & RP2350_DMA_BSWAP) != 0U) {
    ctrl_val |= RP2350_DMA_CTRL_BSWAP;
  }

  prv_putreg(ctrl, RP2350_DMA_CH_AL1_CTRL_OFFSET(channel), ctrl_val);

  return 0;
}

static int prv_prep_xfer(const struct pbl_dma_controller *ctrl, uint8_t channel, void *buf,
                         size_t len, enum pbl_dma_dir dir, uint32_t *width_out,
                         uintptr_t *read_addr_out, uintptr_t *write_addr_out,
                         uint32_t *ctrl_trig_out) {
  const struct pbl_dma_chan_state *state = &ctrl->chans[channel];
  uint32_t al1 = prv_getreg(ctrl, RP2350_DMA_CH_AL1_CTRL_OFFSET(channel));
  uint32_t width;
  uintptr_t read_addr;
  uintptr_t write_addr;
  uint32_t ctrl_trig;

  if ((al1 & RP2350_DMA_CTRL_BUSY) != 0U) {
    return -EBUSY;
  }

  if (dir == PBL_DMA_DEV_TO_MEM) {
    width = state->cfg.src_addr_width;
    read_addr = state->cfg.src_addr;
    write_addr = (uintptr_t)buf;
    ctrl_trig = RP2350_DMA_CTRL_INCR_WRITE;
  } else {
    width = state->cfg.dst_addr_width;
    read_addr = (uintptr_t)buf;
    write_addr = state->cfg.dst_addr;
    ctrl_trig = RP2350_DMA_CTRL_INCR_READ;
  }

  if ((len % width) != 0U || len / width > RP2350_DMA_TRANS_COUNT_COUNT_MASK) {
    return -EINVAL;
  }

  ctrl_trig |= (al1 & (RP2350_DMA_CTRL_TREQ_SEL_MASK | RP2350_DMA_CTRL_HIGH_PRIORITY |
                       RP2350_DMA_CTRL_BSWAP)) |
               PBL_FIELD_PREP(RP2350_DMA_CTRL_DATA_SIZE_MASK, width >> 1) |
               PBL_FIELD_PREP(RP2350_DMA_CTRL_CHAIN_TO_MASK, channel) | RP2350_DMA_CTRL_EN |
               RP2350_DMA_CTRL_READ_ERROR | RP2350_DMA_CTRL_WRITE_ERROR;

  *width_out = width;
  *read_addr_out = read_addr;
  *write_addr_out = write_addr;
  *ctrl_trig_out = ctrl_trig;

  return 0;
}

static int prv_prep_slave_single(const struct pbl_dma_controller *ctrl, uint8_t channel, void *buf,
                                 size_t len, enum pbl_dma_dir dir) {
  const struct pbl_dma_chan_state *state = &ctrl->chans[channel];
  uint32_t width;
  uintptr_t read_addr;
  uintptr_t write_addr;
  uint32_t ctrl_trig;
  int ret;

  ret = prv_prep_xfer(ctrl, channel, buf, len, dir, &width, &read_addr, &write_addr, &ctrl_trig);
  if (ret != 0) {
    return ret;
  }

  prv_dmac(ctrl)->cyclic[channel].active = false;

  if (state->callback != nullptr) {
    prv_putreg(ctrl, RP2350_DMA_INTS0_OFFSET, PBL_BIT(channel));
    prv_putreg(ctrl, RP2350_DMA_INTE0_OFFSET + RP2350_REG_ALIAS_SET, PBL_BIT(channel));
  } else {
    ctrl_trig |= RP2350_DMA_CTRL_IRQ_QUIET;
    prv_putreg(ctrl, RP2350_DMA_INTE0_OFFSET + RP2350_REG_ALIAS_CLR, PBL_BIT(channel));
  }

  prv_putreg(ctrl, RP2350_DMA_CH_READ_ADDR_OFFSET(channel), (uint32_t)read_addr);
  prv_putreg(ctrl, RP2350_DMA_CH_WRITE_ADDR_OFFSET(channel), (uint32_t)write_addr);
  prv_putreg(ctrl, RP2350_DMA_CH_TRANS_COUNT_OFFSET(channel), (uint32_t)(len / width));
  prv_putreg(ctrl, RP2350_DMA_CH_CTRL_TRIG_OFFSET(channel), ctrl_trig);

  return 0;
}

static int prv_prep_dma_cyclic(const struct pbl_dma_controller *ctrl, uint8_t channel, void *buf,
                               size_t buf_len, size_t period_len, enum pbl_dma_dir dir) {
  struct pbl_dma_rp2350_cyclic *cyc = &prv_dmac(ctrl)->cyclic[channel];
  uint32_t width;
  uintptr_t read_addr;
  uintptr_t write_addr;
  uint32_t ctrl_trig;
  uint32_t trans_count;
  int ret;

  if (period_len == 0U || buf_len < period_len || (buf_len % period_len) != 0U ||
      buf_len < RING_MIN_BYTES || buf_len > RING_MAX_BYTES || (buf_len & (buf_len - 1U)) != 0U ||
      ((uintptr_t)buf & (buf_len - 1U)) != 0U) {
    return -EINVAL;
  }

  ret = prv_prep_xfer(ctrl, channel, buf, period_len, dir, &width, &read_addr, &write_addr,
                      &ctrl_trig);
  if (ret != 0) {
    return ret;
  }

  ctrl_trig |= PBL_FIELD_PREP(RP2350_DMA_CTRL_RING_SIZE_MASK, (uint32_t)PBL_CTZ((uint32_t)buf_len));
  if (dir == PBL_DMA_DEV_TO_MEM) {
    ctrl_trig |= RP2350_DMA_CTRL_RING_SEL;
  }

  trans_count =
      PBL_FIELD_PREP(RP2350_DMA_TRANS_COUNT_MODE_MASK, RP2350_DMA_TRANS_COUNT_MODE_TRIGGER_SELF) |
      (uint32_t)(period_len / width);

  cyc->buf = (uintptr_t)buf;
  cyc->buf_len = buf_len;
  cyc->dir = dir;
  cyc->active = true;

  prv_putreg(ctrl, RP2350_DMA_INTS0_OFFSET, PBL_BIT(channel));
  prv_putreg(ctrl, RP2350_DMA_INTE0_OFFSET + RP2350_REG_ALIAS_SET, PBL_BIT(channel));

  prv_putreg(ctrl, RP2350_DMA_CH_READ_ADDR_OFFSET(channel), (uint32_t)read_addr);
  prv_putreg(ctrl, RP2350_DMA_CH_WRITE_ADDR_OFFSET(channel), (uint32_t)write_addr);
  prv_putreg(ctrl, RP2350_DMA_CH_TRANS_COUNT_OFFSET(channel), trans_count);
  prv_putreg(ctrl, RP2350_DMA_CH_CTRL_TRIG_OFFSET(channel), ctrl_trig);

  return 0;
}

static int prv_terminate(const struct pbl_dma_controller *ctrl, uint8_t channel) {
  uint32_t mask = PBL_BIT(channel);
  int ret;

  pbl_irq_lock();
  prv_dmac(ctrl)->cyclic[channel].active = false;
  prv_putreg(ctrl, RP2350_DMA_INTE0_OFFSET + RP2350_REG_ALIAS_CLR, mask);
  pbl_irq_unlock();

  // RP2350-E5: clear EN before raising CHAN_ABORT so the channel cannot re-trigger.
  prv_putreg(ctrl, RP2350_DMA_CH_AL1_CTRL_OFFSET(channel) + RP2350_REG_ALIAS_CLR,
             RP2350_DMA_CTRL_EN);
  prv_putreg(ctrl, RP2350_DMA_CHAN_ABORT_OFFSET, mask);
  ret = PBL_POLL_BUSY_US(
      (prv_getreg(ctrl, RP2350_DMA_CHAN_ABORT_OFFSET) & mask) == 0U &&
          (prv_getreg(ctrl, RP2350_DMA_CH_AL1_CTRL_OFFSET(channel)) & RP2350_DMA_CTRL_BUSY) == 0U,
      1U, ABORT_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }
  prv_putreg(ctrl, RP2350_DMA_INTS0_OFFSET, mask);

  return 0;
}

static int prv_tx_status(const struct pbl_dma_controller *ctrl, uint8_t channel, size_t *residue) {
  const struct pbl_dma_rp2350_cyclic *cyc = &prv_dmac(ctrl)->cyclic[channel];

  pbl_irq_lock();
  if (cyc->active) {
    uint32_t addr_off = (cyc->dir == PBL_DMA_DEV_TO_MEM) ? RP2350_DMA_CH_WRITE_ADDR_OFFSET(channel)
                                                         : RP2350_DMA_CH_READ_ADDR_OFFSET(channel);
    uintptr_t addr = prv_getreg(ctrl, addr_off);

    *residue = cyc->buf_len - (size_t)(addr - cyc->buf);
  } else {
    uint32_t ctrl_val = prv_getreg(ctrl, RP2350_DMA_CH_AL1_CTRL_OFFSET(channel));
    uint32_t count = prv_getreg(ctrl, RP2350_DMA_CH_TRANS_COUNT_OFFSET(channel)) &
                     RP2350_DMA_TRANS_COUNT_COUNT_MASK;

    *residue = (size_t)count << PBL_FIELD_GET(RP2350_DMA_CTRL_DATA_SIZE_MASK, ctrl_val);
  }
  pbl_irq_unlock();

  return 0;
}

void pbl_dma_rp2350_irq_handler(const struct pbl_dma_rp2350 *dma) {
  const struct pbl_dma_controller *ctrl = &dma->ctrl;
  uint32_t ints = prv_getreg(ctrl, RP2350_DMA_INTS0_OFFSET);

  while (ints != 0U) {
    uint8_t ch = (uint8_t)PBL_CTZ(ints);
    uint32_t mask = PBL_BIT(ch);
    struct pbl_dma_rp2350_cyclic *cyc = &dma->cyclic[ch];
    int status = 0;

    ints &= ~mask;
    prv_putreg(ctrl, RP2350_DMA_INTS0_OFFSET, mask);

    if ((prv_getreg(ctrl, RP2350_DMA_CH_AL1_CTRL_OFFSET(ch)) & RP2350_DMA_CTRL_AHB_ERROR) != 0U) {
      prv_putreg(ctrl, RP2350_DMA_INTE0_OFFSET + RP2350_REG_ALIAS_CLR, mask);
      prv_putreg(ctrl, RP2350_DMA_CH_AL1_CTRL_OFFSET(ch) + RP2350_REG_ALIAS_SET,
                 RP2350_DMA_CTRL_READ_ERROR | RP2350_DMA_CTRL_WRITE_ERROR);
      cyc->active = false;
      status = -EIO;
    } else if (!cyc->active) {
      prv_putreg(ctrl, RP2350_DMA_INTE0_OFFSET + RP2350_REG_ALIAS_CLR, mask);
    }

    pbl_dma_complete(ctrl, ch, status);
  }
}

const struct pbl_dma_controller_ops pbl_dma_rp2350_ops = {
  .slave_config = prv_slave_config,
  .prep_slave_single = prv_prep_slave_single,
  .prep_dma_cyclic = prv_prep_dma_cyclic,
  .terminate = prv_terminate,
  .tx_status = prv_tx_status,
};

#include PBL_DT_INSTANCES(raspberrypi_rp2350_dma)
