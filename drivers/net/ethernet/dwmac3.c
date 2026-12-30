/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "dwmac.h"
#include "dwmac3_regs.h"

#include <errno.h>
#include <string.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/net/ethernet.h>
#include <pbl/drivers/net/mdio.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/kernel/barrier.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_ethernet_dwmac3, CONFIG_DRIVER_ETHERNET_LOG_LEVEL);

// The DMA reset completes only with the PHY's clocks running
#define RESET_TIMEOUT_US 100000U
#define MDIO_TIMEOUT_US  10000U
#define FLUSH_TIMEOUT_US 1000U
// A frame leaving the transmit FIFO at 10 Mb/s
#define STOP_DRAIN_US 1500U

#define FRAME_MIN PBL_ETH_HDR_LEN

#define MACCR_MANAGED                                                                           \
  (DWMAC3_MACCR_RE | DWMAC3_MACCR_TE | DWMAC3_MACCR_APCS | DWMAC3_MACCR_DM | DWMAC3_MACCR_FES | \
   DWMAC3_MACCR_CST)

#define DMASR_HANDLED                                                                           \
  (DWMAC3_DMASR_TS | DWMAC3_DMASR_TPS | DWMAC3_DMASR_TBU | DWMAC3_DMASR_TJT | DWMAC3_DMASR_RO | \
   DWMAC3_DMASR_TU | DWMAC3_DMASR_RS | DWMAC3_DMASR_RBU | DWMAC3_DMASR_RPS | DWMAC3_DMASR_RWT | \
   DWMAC3_DMASR_ETS | DWMAC3_DMASR_FBE | DWMAC3_DMASR_ERS | DWMAC3_DMASR_AIS | DWMAC3_DMASR_NIS)

static_assert(DWMAC_BUF_SIZE >= PBL_ETH_FRAME_MAX, "buffers hold a frame");
static_assert(DWMAC_BUF_SIZE <= DWMAC3_TDES1_TBS1_MASK, "buffer length field too narrow");

static const struct pbl_eth_dwmac *prv_from_eth(const struct pbl_eth *eth) {
  return PBL_CONTAINER_OF(eth, const struct pbl_eth_dwmac, eth);
}

static inline uint32_t prv_read(uintptr_t base, uint32_t offset) {
  return pbl_readl(base + offset);
}

static inline void prv_write(uintptr_t base, uint32_t offset, uint32_t value) {
  pbl_writel(value, base + offset);
}

static inline void prv_modify(uintptr_t base, uint32_t offset, uint32_t clear, uint32_t set) {
  pbl_modifyl(clear, set, base + offset);
}

/* MDIO */

// The divider goes with every transaction: a MAC reset clears it
static int prv_mdio_xfer(const struct pbl_mdio_dwmac *m, uint8_t addr, uint8_t reg, uint32_t mw) {
  prv_write(m->base, DWMAC3_MACMIIAR,
            ((uint32_t)addr << DWMAC3_MACMIIAR_PA_SHIFT) |
                ((uint32_t)reg << DWMAC3_MACMIIAR_MR_SHIFT) |
                (m->state->cr << DWMAC3_MACMIIAR_CR_SHIFT) | mw | DWMAC3_MACMIIAR_MB);

  return pbl_eth_dwmac__wait_clear(m->base + DWMAC3_MACMIIAR, DWMAC3_MACMIIAR_MB, MDIO_TIMEOUT_US);
}

static int prv_mdio_read(const struct pbl_mdio *mdio, uint8_t addr, uint8_t reg, uint16_t *val) {
  const struct pbl_mdio_dwmac *m = pbl_mdio_dwmac__from_mdio(mdio);
  int ret;

  ret = pbl_eth_dwmac__wait_clear(m->base + DWMAC3_MACMIIAR, DWMAC3_MACMIIAR_MB, MDIO_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  ret = prv_mdio_xfer(m, addr, reg, 0U);
  if (ret != 0) {
    return ret;
  }

  *val = (uint16_t)prv_read(m->base, DWMAC3_MACMIIDR);

  return 0;
}

static int prv_mdio_write(const struct pbl_mdio *mdio, uint8_t addr, uint8_t reg, uint16_t val) {
  const struct pbl_mdio_dwmac *m = pbl_mdio_dwmac__from_mdio(mdio);
  int ret;

  ret = pbl_eth_dwmac__wait_clear(m->base + DWMAC3_MACMIIAR, DWMAC3_MACMIIAR_MB, MDIO_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  prv_write(m->base, DWMAC3_MACMIIDR, val);

  return prv_mdio_xfer(m, addr, reg, DWMAC3_MACMIIAR_MW);
}

// The MAC leaves its reset, which holds the bus, only with all its clocks
static int prv_mdio_init(const struct pbl_mdio *mdio) {
  const struct pbl_mdio_dwmac *m = pbl_mdio_dwmac__from_mdio(mdio);
  int ret;

  ret = pbl_mdio_dwmac__init(mdio);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&m->clk_tx);
  if (ret != 0) {
    goto err_clk;
  }

  ret = pbl_clk_enable(&m->clk_rx);
  if (ret != 0) {
    goto err_clk_tx;
  }

  ret = pbl_eth_dwmac__wait_clear(m->base + DWMAC3_DMABMR, DWMAC3_DMABMR_SWR, RESET_TIMEOUT_US);
  if (ret != 0) {
    PBL_LOG_ERR("MAC held in reset: no clock from the PHY?");
    goto err_clk_rx;
  }

  return 0;

err_clk_rx:
  (void)pbl_clk_disable(&m->clk_rx);
err_clk_tx:
  (void)pbl_clk_disable(&m->clk_tx);
err_clk:
  (void)pbl_clk_disable(&m->clk);

  return ret;
}

const struct pbl_mdio_ops pbl_mdio_dwmac3__ops = {
  .init = prv_mdio_init,
  .read = prv_mdio_read,
  .write = prv_mdio_write,
};

/* MAC */

static int prv_init(const struct pbl_eth *eth, const uint8_t addr[PBL_ETH_ADDR_LEN]) {
  const struct pbl_eth_dwmac *e = prv_from_eth(eth);
  int ret;

  ret = pbl_pinctrl_select_state(&e->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  if (e->glue->init != nullptr) {
    ret = e->glue->init(e);
    if (ret != 0) {
      return ret;
    }
  }

  ret = pbl_eth_dwmac__enable_clocks(e);
  if (ret != 0) {
    return ret;
  }

  prv_modify(e->base, DWMAC3_DMABMR, 0U, DWMAC3_DMABMR_SWR);
  ret = pbl_eth_dwmac__wait_clear(e->base + DWMAC3_DMABMR, DWMAC3_DMABMR_SWR, RESET_TIMEOUT_US);
  if (ret != 0) {
    PBL_LOG_ERR("Reset timed out: no clock from the PHY?");
    (void)pbl_clk_disable(&e->clk_rx);
    (void)pbl_clk_disable(&e->clk_tx);
    (void)pbl_clk_disable(&e->clk_mac);
    return ret;
  }

  // The statistics counters stay, their interrupts are of no use
  prv_write(e->base, DWMAC3_MMCRIMR, UINT32_MAX);
  prv_write(e->base, DWMAC3_MMCTIMR, UINT32_MAX);
  prv_write(e->base, DWMAC3_MACIMR, DWMAC3_MACIMR_PMTIM | DWMAC3_MACIMR_TSTIM);

  prv_write(e->base, DWMAC3_DMABMR,
            DWMAC3_DMABMR_AAL | DWMAC3_DMABMR_FB | (e->pbl_mult ? DWMAC3_DMABMR_PBLX : 0U) |
                ((uint32_t)e->pbl << DWMAC3_DMABMR_PBL_SHIFT));
  prv_write(e->base, DWMAC3_DMAOMR, DWMAC3_DMAOMR_TSF | DWMAC3_DMAOMR_RSF);

  // Padding and FCS are stripped from received frames
  prv_modify(e->base, DWMAC3_MACCR, MACCR_MANAGED, DWMAC3_MACCR_APCS | DWMAC3_MACCR_CST);
  prv_write(e->base, DWMAC3_MACFFR, 0U);
  prv_write(e->base, DWMAC3_MACA0HR, pbl_get_le16(&addr[4]));
  prv_write(e->base, DWMAC3_MACA0LR, pbl_get_le32(addr));

  return 0;
}

static void prv_rx_give(const struct pbl_eth_dwmac *e, uint32_t i) {
  struct pbl_eth_dwmac_desc *d = &e->rx_desc[i];

  // Lines evicted while the DMA writes would overwrite the frame
  pbl_dcache_invalidate_range(e->rx_buf[i], DWMAC_BUF_SIZE);

  d->des[1] = DWMAC_BUF_SIZE | (i == CONFIG_ETH_DWMAC_RX_BUFS - 1U ? DWMAC3_RDES1_RER : 0U);
  d->des[2] = (uint32_t)(uintptr_t)e->rx_buf[i];
  d->des[3] = 0U;
  pbl_dma_wmb();
  d->des[0] = DWMAC3_RDES0_OWN;
}

static int prv_start(const struct pbl_eth *eth) {
  const struct pbl_eth_dwmac *e = prv_from_eth(eth);
  struct pbl_eth_dwmac_state *state = e->state;
  int ret;

  *state = (struct pbl_eth_dwmac_state){0};

  memset((void *)e->tx_desc, 0, sizeof(*e->tx_desc) * CONFIG_ETH_DWMAC_TX_BUFS);
  e->tx_desc[CONFIG_ETH_DWMAC_TX_BUFS - 1U].des[0] = DWMAC3_TDES0_TER;
  for (uint32_t i = 0U; i < CONFIG_ETH_DWMAC_RX_BUFS; i++) {
    prv_rx_give(e, i);
  }
  pbl_wmb();

  prv_write(e->base, DWMAC3_DMATDLAR, (uint32_t)(uintptr_t)e->tx_desc);
  prv_write(e->base, DWMAC3_DMARDLAR, (uint32_t)(uintptr_t)e->rx_desc);

  prv_write(e->base, DWMAC3_DMASR, DMASR_HANDLED);
  prv_write(e->base, DWMAC3_DMAIER,
            DWMAC3_DMAIER_NIE | DWMAC3_DMAIER_AIE | DWMAC3_DMAIER_TIE | DWMAC3_DMAIER_RIE |
                DWMAC3_DMAIER_RBUE | DWMAC3_DMAIER_FBEE);

  if (e->glue->start != nullptr) {
    e->glue->start(e);
  }

  prv_modify(e->base, DWMAC3_MACCR, 0U, DWMAC3_MACCR_TE);
  // The flush ends in the transmit clock domain
  prv_modify(e->base, DWMAC3_DMAOMR, 0U, DWMAC3_DMAOMR_FTF);
  ret = pbl_eth_dwmac__wait_clear(e->base + DWMAC3_DMAOMR, DWMAC3_DMAOMR_FTF, FLUSH_TIMEOUT_US);
  if (ret != 0) {
    PBL_LOG_ERR("Transmit FIFO flush timed out");
    prv_modify(e->base, DWMAC3_MACCR, DWMAC3_MACCR_TE, 0U);
    prv_write(e->base, DWMAC3_DMAIER, 0U);
    prv_write(e->base, DWMAC3_DMASR, DMASR_HANDLED);
    if (e->glue->stop != nullptr) {
      e->glue->stop(e);
    }
    return ret;
  }

  prv_modify(e->base, DWMAC3_DMAOMR, 0U, DWMAC3_DMAOMR_ST);
  prv_modify(e->base, DWMAC3_MACCR, 0U, DWMAC3_MACCR_RE);
  prv_modify(e->base, DWMAC3_DMAOMR, 0U, DWMAC3_DMAOMR_SR);

  pbl_irq_enable(e->irq);

  return 0;
}

static int prv_stop(const struct pbl_eth *eth) {
  const struct pbl_eth_dwmac *e = prv_from_eth(eth);

  pbl_irq_disable(e->irq);

  prv_modify(e->base, DWMAC3_DMAOMR, DWMAC3_DMAOMR_ST, 0U);
  pbl_busy_wait_us(STOP_DRAIN_US);
  prv_modify(e->base, DWMAC3_MACCR, DWMAC3_MACCR_TE | DWMAC3_MACCR_RE, 0U);
  pbl_busy_wait_us(STOP_DRAIN_US);
  prv_modify(e->base, DWMAC3_DMAOMR, DWMAC3_DMAOMR_SR, 0U);

  prv_write(e->base, DWMAC3_DMAIER, 0U);
  prv_write(e->base, DWMAC3_DMASR, DMASR_HANDLED);

  if (e->glue->stop != nullptr) {
    e->glue->stop(e);
  }

  return 0;
}

static int prv_adjust_link(const struct pbl_eth *eth, const struct pbl_net_phy_link *link) {
  const struct pbl_eth_dwmac *e = prv_from_eth(eth);
  uint32_t set = 0U;

  if (link->full_duplex) {
    set |= DWMAC3_MACCR_DM;
  }
  if (link->speed == PBL_NET_PHY_SPEED_100) {
    set |= DWMAC3_MACCR_FES;
  }

  prv_modify(e->base, DWMAC3_MACCR, DWMAC3_MACCR_DM | DWMAC3_MACCR_FES, set);

  PBL_LOG_DBG("Link %u Mb/s %s duplex", link->speed == PBL_NET_PHY_SPEED_100 ? 100U : 10U,
              link->full_duplex ? "full" : "half");

  return 0;
}

static void prv_tx_reclaim(const struct pbl_eth_dwmac *e) {
  struct pbl_eth_dwmac_state *state = e->state;

  while (state->tx_count > 0U) {
    uint32_t des0 = e->tx_desc[state->tx_tail].des[0];

    if ((des0 & DWMAC3_TDES0_OWN) != 0U) {
      break;
    }

    if ((des0 & DWMAC3_TDES0_ES) != 0U) {
      state->tx_errors++;
    }

    state->tx_tail = (state->tx_tail + 1U) % CONFIG_ETH_DWMAC_TX_BUFS;
    state->tx_count--;
  }
}

static int prv_send(const struct pbl_eth *eth, const struct pbl_eth_buf *bufs, size_t num_bufs,
                    size_t len, uint32_t flags) {
  const struct pbl_eth_dwmac *e = prv_from_eth(eth);
  struct pbl_eth_dwmac_state *state = e->state;
  struct pbl_eth_dwmac_desc *d;
  uint8_t *buf;
  size_t off = 0U;
  uint32_t i;

  prv_tx_reclaim(e);
  if (state->tx_count == CONFIG_ETH_DWMAC_TX_BUFS) {
    return -ENOBUFS;
  }

  i = state->tx_head;
  d = &e->tx_desc[i];
  buf = e->tx_buf[i];

  for (size_t n = 0U; n < num_bufs; n++) {
    memcpy(&buf[off], bufs[n].data, bufs[n].len);
    off += bufs[n].len;
  }

  pbl_dcache_flush_range(buf, len);

  d->des[1] = (uint32_t)len & DWMAC3_TDES1_TBS1_MASK;
  d->des[2] = (uint32_t)(uintptr_t)buf;
  d->des[3] = 0U;
  pbl_dma_wmb();
  d->des[0] = DWMAC3_TDES0_OWN | DWMAC3_TDES0_IC | DWMAC3_TDES0_FS | DWMAC3_TDES0_LS |
              ((flags & PBL_ETH_TX_CSUM) != 0U ? DWMAC3_TDES0_CIC_FULL : 0U) |
              (i == CONFIG_ETH_DWMAC_TX_BUFS - 1U ? DWMAC3_TDES0_TER : 0U);

  state->tx_head = (i + 1U) % CONFIG_ETH_DWMAC_TX_BUFS;
  state->tx_count++;

  pbl_wmb();
  prv_write(e->base, DWMAC3_DMATPDR, 0U);

  return 0;
}

// Every frame fits one buffer, so one in several is an error, dropped with the rest
static int prv_recv(const struct pbl_eth *eth, void *buf, size_t len) {
  const struct pbl_eth_dwmac *e = prv_from_eth(eth);
  struct pbl_eth_dwmac_state *state = e->state;

  for (uint32_t n = 0U; n < CONFIG_ETH_DWMAC_RX_BUFS; n++) {
    uint32_t i = state->rx_next;
    uint32_t des0 = e->rx_desc[i].des[0];
    uint32_t fl;
    int ret;

    if ((des0 & DWMAC3_RDES0_OWN) != 0U) {
      return -EAGAIN;
    }
    pbl_dma_rmb();

    fl = PBL_FIELD_GET(DWMAC3_RDES0_FL_MASK, des0);

    if ((des0 & DWMAC3_RDES0_ES) != 0U ||
        (des0 & (DWMAC3_RDES0_FS | DWMAC3_RDES0_LS)) != (DWMAC3_RDES0_FS | DWMAC3_RDES0_LS) ||
        fl < FRAME_MIN || fl > PBL_ETH_FRAME_MAX) {
      state->rx_dropped++;
      ret = 0;
    } else if (fl > len) {
      state->rx_dropped++;
      ret = -EMSGSIZE;
    } else {
      pbl_dcache_invalidate_range(e->rx_buf[i], fl);
      memcpy(buf, e->rx_buf[i], fl);
      ret = (int)fl;
    }

    prv_rx_give(e, i);
    state->rx_next = (i + 1U) % CONFIG_ETH_DWMAC_RX_BUFS;

    pbl_wmb();
    prv_write(e->base, DWMAC3_DMARPDR, 0U);

    if (ret != 0) {
      return ret;
    }
  }

  return -EAGAIN;
}

static int prv_set_filter(const struct pbl_eth *eth, uint32_t flags,
                          const uint8_t (*mcast)[PBL_ETH_ADDR_LEN], size_t num_mcast) {
  const struct pbl_eth_dwmac *e = prv_from_eth(eth);
  uint32_t ht[2] = {0U, 0U};
  uint32_t ffr = 0U;

  if ((flags & PBL_ETH_FILTER_PROMISC) != 0U) {
    ffr |= DWMAC3_MACFFR_PR;
  }
  if ((flags & PBL_ETH_FILTER_ALLMULTI) != 0U) {
    ffr |= DWMAC3_MACFFR_PM;
  }

  for (size_t i = 0U; i < num_mcast; i++) {
    uint32_t bin = pbl_eth_dwmac__hash_bin(mcast[i]);

    ht[bin / 32U] |= PBL_BIT(bin % 32U);
  }

  if (num_mcast > 0U) {
    ffr |= DWMAC3_MACFFR_HMC;
  }

  prv_write(e->base, DWMAC3_MACHTLR, ht[0]);
  prv_write(e->base, DWMAC3_MACHTHR, ht[1]);
  prv_write(e->base, DWMAC3_MACFFR, ffr);

  return 0;
}

void pbl_eth_dwmac3__irq(const struct pbl_eth_dwmac *e) {
  uint32_t sr = prv_read(e->base, DWMAC3_DMASR) & DMASR_HANDLED;

  prv_write(e->base, DWMAC3_DMASR, sr);

  if ((sr & DWMAC3_DMASR_FBE) != 0U) {
    e->state->bus_errors++;
  }

  if ((sr & (DWMAC3_DMASR_RS | DWMAC3_DMASR_RBU)) != 0U) {
    pbl_eth_report_rx(&e->eth);
  }

  if ((sr & DWMAC3_DMASR_TS) != 0U) {
    pbl_eth_report_tx(&e->eth);
  }
}

// Checksum insertion needs whole frames in the transmit FIFO, which store and forward keeps
const struct pbl_eth_ops pbl_eth_dwmac3__ops = {
  .caps = PBL_ETH_CAP_TX_CSUM,
  .init = prv_init,
  .start = prv_start,
  .stop = prv_stop,
  .adjust_link = prv_adjust_link,
  .send = prv_send,
  .recv = prv_recv,
  .set_filter = prv_set_filter,
};

const struct pbl_eth_ops pbl_eth_dwmac3_nocsum__ops = {
  .init = prv_init,
  .start = prv_start,
  .stop = prv_stop,
  .adjust_link = prv_adjust_link,
  .send = prv_send,
  .recv = prv_recv,
  .set_filter = prv_set_filter,
};
