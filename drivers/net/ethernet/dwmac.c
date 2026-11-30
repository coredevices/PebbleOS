/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "dwmac.h"

#include "dwmac_regs.h"

#include <errno.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/net/ethernet.h>
#include <pbl/drivers/net/mdio.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/kernel/barrier.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/section.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_ethernet_dwmac, CONFIG_DRIVER_ETHERNET_LOG_LEVEL);

// The DMA reset completes only with the PHY's clocks running
#define RESET_TIMEOUT_US 100000U
#define MDIO_TIMEOUT_US  10000U
// A frame leaving the transmit FIFO at 10 Mb/s
#define STOP_DRAIN_US 1500U

#define FRAME_MIN PBL_ETH_HDR_LEN
#define HASH_BINS 64U

#define DMACSR_HANDLED                                                                            \
  (DWMAC_DMACSR_TI | DWMAC_DMACSR_TPS | DWMAC_DMACSR_TBU | DWMAC_DMACSR_RI | DWMAC_DMACSR_RBU |   \
   DWMAC_DMACSR_RPS | DWMAC_DMACSR_RWT | DWMAC_DMACSR_ETI | DWMAC_DMACSR_ERI | DWMAC_DMACSR_FBE | \
   DWMAC_DMACSR_CDE | DWMAC_DMACSR_AIS | DWMAC_DMACSR_NIS)

#define RDES3_WB_ERRORS                                                            \
  (DWMAC_RDES3_WB_ES | DWMAC_RDES3_WB_DE | DWMAC_RDES3_WB_RE | DWMAC_RDES3_WB_OE | \
   DWMAC_RDES3_WB_RWT | DWMAC_RDES3_WB_GP | DWMAC_RDES3_WB_CE | DWMAC_RDES3_WB_CTXT)

struct pbl_mdio_dwmac_state {
  uint32_t cr;
};

struct pbl_mdio_dwmac {
  // MDIO bus.
  struct pbl_mdio mdio;
  // Driver state.
  struct pbl_mdio_dwmac_state *state;
  // Register base of the MAC.
  uintptr_t base;
  // Bus clock of the MAC, whose rate sets the MDC divider.
  struct pbl_clk clk;
  // Pin states of the MAC, MDIO pins among them.
  struct pbl_pinctrl pinctrl;
};

static_assert(DWMAC_BUF_SIZE % PBL_DCACHE_LINE_SIZE == 0U, "buffers share cache lines");
static_assert(DWMAC_BUF_SIZE >= PBL_ETH_FRAME_MAX, "buffers hold a frame");
static_assert(DWMAC_BUF_SIZE <= DWMAC_TDES2_B1L_MASK, "buffer length field too narrow");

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

static int prv_wait_clear(uintptr_t base, uint32_t offset, uint32_t mask, uint32_t timeout_us) {
  for (uint32_t us = 0U; us < timeout_us; us++) {
    if ((prv_read(base, offset) & mask) == 0U) {
      return 0;
    }
    pbl_busy_wait_us(1U);
  }

  return (prv_read(base, offset) & mask) == 0U ? 0 : -ETIMEDOUT;
}

/* MDIO */

static const struct pbl_mdio_dwmac *prv_from_mdio(const struct pbl_mdio *mdio) {
  return PBL_CONTAINER_OF(mdio, const struct pbl_mdio_dwmac, mdio);
}

// MDC within 2.5 MHz, as the MAC's own divider table sets it from the bus clock
static uint32_t prv_mdc_divider(uint64_t rate_hz) {
  if (rate_hz < 35000000U) {
    return DWMAC_MACMDIOAR_CR_DIV16;
  }
  if (rate_hz < 60000000U) {
    return DWMAC_MACMDIOAR_CR_DIV26;
  }
  if (rate_hz < 100000000U) {
    return DWMAC_MACMDIOAR_CR_DIV42;
  }
  if (rate_hz < 150000000U) {
    return DWMAC_MACMDIOAR_CR_DIV62;
  }
  if (rate_hz < 250000000U) {
    return DWMAC_MACMDIOAR_CR_DIV102;
  }
  return DWMAC_MACMDIOAR_CR_DIV124;
}

static int prv_mdio_init(const struct pbl_mdio *mdio) {
  const struct pbl_mdio_dwmac *m = prv_from_mdio(mdio);
  uint64_t rate_mhz;
  int ret;

  ret = pbl_device_init(&m->clk.ctrl->dev);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&m->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_get_rate(&m->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  m->state->cr = prv_mdc_divider(rate_mhz / 1000U);

  return pbl_pinctrl_select_state(&m->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
}

// The divider goes with every transaction: a MAC reset clears it
static int prv_mdio_xfer(const struct pbl_mdio_dwmac *m, uint8_t addr, uint8_t reg, uint32_t moc) {
  int ret;

  ret = prv_wait_clear(m->base, DWMAC_MACMDIOAR, DWMAC_MACMDIOAR_MB, MDIO_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  prv_write(m->base, DWMAC_MACMDIOAR,
            ((uint32_t)addr << DWMAC_MACMDIOAR_PA_SHIFT) |
                ((uint32_t)reg << DWMAC_MACMDIOAR_RDA_SHIFT) | m->state->cr | moc |
                DWMAC_MACMDIOAR_MB);

  return prv_wait_clear(m->base, DWMAC_MACMDIOAR, DWMAC_MACMDIOAR_MB, MDIO_TIMEOUT_US);
}

static int prv_mdio_read(const struct pbl_mdio *mdio, uint8_t addr, uint8_t reg, uint16_t *val) {
  const struct pbl_mdio_dwmac *m = prv_from_mdio(mdio);
  int ret;

  ret = prv_mdio_xfer(m, addr, reg, DWMAC_MACMDIOAR_MOC_RD);
  if (ret != 0) {
    return ret;
  }

  *val = (uint16_t)prv_read(m->base, DWMAC_MACMDIODR);

  return 0;
}

static int prv_mdio_write(const struct pbl_mdio *mdio, uint8_t addr, uint8_t reg, uint16_t val) {
  const struct pbl_mdio_dwmac *m = prv_from_mdio(mdio);
  int ret;

  ret = prv_wait_clear(m->base, DWMAC_MACMDIOAR, DWMAC_MACMDIOAR_MB, MDIO_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  prv_write(m->base, DWMAC_MACMDIODR, val);

  return prv_mdio_xfer(m, addr, reg, DWMAC_MACMDIOAR_MOC_WR);
}

static const struct pbl_mdio_ops s_mdio_ops = {
  .init = prv_mdio_init,
  .read = prv_mdio_read,
  .write = prv_mdio_write,
};

/* MAC */

static int prv_enable_clocks(const struct pbl_eth_dwmac *e) {
  int ret;

  ret = pbl_clk_enable(&e->clk_mac);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&e->clk_tx);
  if (ret != 0) {
    (void)pbl_clk_disable(&e->clk_mac);
    return ret;
  }

  ret = pbl_clk_enable(&e->clk_rx);
  if (ret != 0) {
    (void)pbl_clk_disable(&e->clk_tx);
    (void)pbl_clk_disable(&e->clk_mac);
    return ret;
  }

  return 0;
}

static void prv_set_addr(const struct pbl_eth_dwmac *e, const uint8_t addr[PBL_ETH_ADDR_LEN]) {
  // The low register write commits the address
  prv_write(e->base, DWMAC_MACA0HR, DWMAC_MACA0HR_AE | pbl_get_le16(&addr[4]));
  prv_write(e->base, DWMAC_MACA0LR, pbl_get_le32(addr));
}

static int prv_init(const struct pbl_eth *eth, const uint8_t addr[PBL_ETH_ADDR_LEN]) {
  const struct pbl_eth_dwmac *e = prv_from_eth(eth);
  uint64_t rate_mhz;
  int ret;

  ret = pbl_device_init(&e->clk_mac.ctrl->dev);
  if (ret != 0) {
    return ret;
  }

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

  ret = prv_enable_clocks(e);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_get_rate(&e->clk_mac, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  prv_modify(e->base, DWMAC_DMAMR, 0U, DWMAC_DMAMR_SWR);
  ret = prv_wait_clear(e->base, DWMAC_DMAMR, DWMAC_DMAMR_SWR, RESET_TIMEOUT_US);
  if (ret != 0) {
    PBL_LOG_ERR("Reset timed out: no clock from the PHY?");
    return ret;
  }

  prv_write(e->base, DWMAC_MAC1USTCR, (uint32_t)(rate_mhz / 1000000000U) - 1U);

  // The statistics counters stay, their interrupts are of no use
  prv_write(e->base, DWMAC_MMCRIMR, UINT32_MAX);
  prv_write(e->base, DWMAC_MMCTIMR, UINT32_MAX);

  prv_write(e->base, DWMAC_DMASBMR, DWMAC_DMASBMR_AAL | DWMAC_DMASBMR_FB);
  prv_write(e->base, DWMAC_DMACCR, e->pbl_x8 ? DWMAC_DMACCR_PBLX8 : 0U);
  prv_write(e->base, DWMAC_DMACTCR, (uint32_t)e->pbl << DWMAC_DMACTCR_TPBL_SHIFT);
  prv_write(e->base, DWMAC_DMACRCR,
            ((uint32_t)e->pbl << DWMAC_DMACRCR_RPBL_SHIFT) |
                (DWMAC_BUF_SIZE << DWMAC_DMACRCR_RBSZ_SHIFT));
  prv_write(e->base, DWMAC_MTLTQOMR, DWMAC_MTLTQOMR_TSF);
  prv_write(e->base, DWMAC_MTLRQOMR, DWMAC_MTLRQOMR_RSF);

  // Padding and FCS are stripped from received frames
  prv_write(e->base, DWMAC_MACCR, DWMAC_MACCR_ACS | DWMAC_MACCR_CST);
  prv_write(e->base, DWMAC_MACPFR, 0U);
  prv_set_addr(e, addr);

  PBL_LOG_DBG("MAC version 0x%04lX", (unsigned long)(prv_read(e->base, DWMAC_MACVR) & 0xFFFFU));

  return 0;
}

static void prv_rx_give(const struct pbl_eth_dwmac *e, uint32_t i) {
  struct pbl_eth_dwmac_desc *d = &e->rx_desc[i];

  // Lines evicted while the DMA writes would overwrite the frame
  pbl_dcache_invalidate_range(e->rx_buf[i], DWMAC_BUF_SIZE);

  d->des[0] = (uint32_t)(uintptr_t)e->rx_buf[i];
  d->des[1] = 0U;
  d->des[2] = 0U;
  pbl_dma_wmb();
  d->des[3] = DWMAC_RDES3_OWN | DWMAC_RDES3_IOC | DWMAC_RDES3_BUF1V;
}

static int prv_start(const struct pbl_eth *eth) {
  const struct pbl_eth_dwmac *e = prv_from_eth(eth);
  struct pbl_eth_dwmac_state *state = e->state;

  *state = (struct pbl_eth_dwmac_state){0};

  memset((void *)e->tx_desc, 0, sizeof(*e->tx_desc) * CONFIG_ETH_DWMAC_TX_BUFS);
  for (uint32_t i = 0U; i < CONFIG_ETH_DWMAC_RX_BUFS; i++) {
    prv_rx_give(e, i);
  }
  pbl_wmb();

  prv_write(e->base, DWMAC_DMACTDRLR, CONFIG_ETH_DWMAC_TX_BUFS - 1U);
  prv_write(e->base, DWMAC_DMACTDLAR, (uint32_t)(uintptr_t)e->tx_desc);
  prv_write(e->base, DWMAC_DMACTDTPR, (uint32_t)(uintptr_t)e->tx_desc);
  prv_write(e->base, DWMAC_DMACRDRLR, CONFIG_ETH_DWMAC_RX_BUFS - 1U);
  prv_write(e->base, DWMAC_DMACRDLAR, (uint32_t)(uintptr_t)e->rx_desc);

  prv_write(e->base, DWMAC_DMACSR, DMACSR_HANDLED);
  prv_write(e->base, DWMAC_DMACIER,
            DWMAC_DMACIER_NIE | DWMAC_DMACIER_AIE | DWMAC_DMACIER_TIE | DWMAC_DMACIER_RIE |
                DWMAC_DMACIER_RBUE | DWMAC_DMACIER_FBEE);

  if (e->glue->start != nullptr) {
    e->glue->start(e);
  }

  prv_modify(e->base, DWMAC_DMACTCR, 0U, DWMAC_DMACTCR_ST);
  prv_modify(e->base, DWMAC_DMACRCR, 0U, DWMAC_DMACRCR_SR);
  prv_modify(e->base, DWMAC_MACCR, 0U, DWMAC_MACCR_TE | DWMAC_MACCR_RE);
  prv_write(e->base, DWMAC_DMACRDTPR,
            (uint32_t)(uintptr_t)&e->rx_desc[CONFIG_ETH_DWMAC_RX_BUFS - 1U]);

  pbl_irq_enable(e->irq);

  return 0;
}

static int prv_stop(const struct pbl_eth *eth) {
  const struct pbl_eth_dwmac *e = prv_from_eth(eth);

  pbl_irq_disable(e->irq);

  prv_modify(e->base, DWMAC_DMACTCR, DWMAC_DMACTCR_ST, 0U);
  pbl_busy_wait_us(STOP_DRAIN_US);
  prv_modify(e->base, DWMAC_MACCR, DWMAC_MACCR_TE | DWMAC_MACCR_RE, 0U);
  pbl_busy_wait_us(STOP_DRAIN_US);
  prv_modify(e->base, DWMAC_DMACRCR, DWMAC_DMACRCR_SR, 0U);

  prv_write(e->base, DWMAC_DMACIER, 0U);
  prv_write(e->base, DWMAC_DMACSR, DMACSR_HANDLED);

  if (e->glue->stop != nullptr) {
    e->glue->stop(e);
  }

  return 0;
}

static int prv_adjust_link(const struct pbl_eth *eth, const struct pbl_net_phy_link *link) {
  const struct pbl_eth_dwmac *e = prv_from_eth(eth);
  uint32_t set = 0U;

  if (link->full_duplex) {
    set |= DWMAC_MACCR_DM;
  }
  if (link->speed == PBL_NET_PHY_SPEED_100) {
    set |= DWMAC_MACCR_FES;
  }

  prv_modify(e->base, DWMAC_MACCR, DWMAC_MACCR_DM | DWMAC_MACCR_FES, set);

  PBL_LOG_DBG("Link %u Mb/s %s duplex", link->speed == PBL_NET_PHY_SPEED_100 ? 100U : 10U,
              link->full_duplex ? "full" : "half");

  return 0;
}

static void prv_tx_reclaim(const struct pbl_eth_dwmac *e) {
  struct pbl_eth_dwmac_state *state = e->state;

  while (state->tx_count > 0U) {
    uint32_t des3 = e->tx_desc[state->tx_tail].des[3];

    if ((des3 & DWMAC_TDES3_OWN) != 0U) {
      break;
    }

    if ((des3 & DWMAC_TDES3_ES) != 0U) {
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

  d->des[0] = (uint32_t)(uintptr_t)buf;
  d->des[1] = 0U;
  d->des[2] = DWMAC_TDES2_IOC | ((uint32_t)len & DWMAC_TDES2_B1L_MASK);
  pbl_dma_wmb();
  d->des[3] = DWMAC_TDES3_OWN | DWMAC_TDES3_FD | DWMAC_TDES3_LD |
              ((flags & PBL_ETH_TX_CSUM) != 0U ? DWMAC_TDES3_CIC_FULL : 0U) |
              ((uint32_t)len & DWMAC_TDES3_FL_MASK);

  state->tx_head = (i + 1U) % CONFIG_ETH_DWMAC_TX_BUFS;
  state->tx_count++;

  pbl_wmb();
  prv_write(e->base, DWMAC_DMACTDTPR, (uint32_t)(uintptr_t)&e->tx_desc[state->tx_head]);

  return 0;
}

// Every frame fits one buffer, so one in several is an error, dropped with the rest
static int prv_recv(const struct pbl_eth *eth, void *buf, size_t len) {
  const struct pbl_eth_dwmac *e = prv_from_eth(eth);
  struct pbl_eth_dwmac_state *state = e->state;

  for (uint32_t n = 0U; n < CONFIG_ETH_DWMAC_RX_BUFS; n++) {
    uint32_t i = state->rx_next;
    uint32_t des3 = e->rx_desc[i].des[3];
    uint32_t pl;
    int ret;

    if ((des3 & DWMAC_RDES3_WB_OWN) != 0U) {
      return -EAGAIN;
    }
    pbl_dma_rmb();

    pl = des3 & DWMAC_RDES3_WB_PL_MASK;

    if ((des3 & RDES3_WB_ERRORS) != 0U ||
        (des3 & (DWMAC_RDES3_WB_FD | DWMAC_RDES3_WB_LD)) !=
            (DWMAC_RDES3_WB_FD | DWMAC_RDES3_WB_LD) ||
        pl < FRAME_MIN || pl > PBL_ETH_FRAME_MAX) {
      state->rx_dropped++;
      ret = 0;
    } else if (pl > len) {
      state->rx_dropped++;
      ret = -EMSGSIZE;
    } else {
      pbl_dcache_invalidate_range(e->rx_buf[i], pl);
      memcpy(buf, e->rx_buf[i], pl);
      ret = (int)pl;
    }

    prv_rx_give(e, i);
    state->rx_next = (i + 1U) % CONFIG_ETH_DWMAC_RX_BUFS;

    pbl_wmb();
    prv_write(e->base, DWMAC_DMACRDTPR, (uint32_t)(uintptr_t)&e->rx_desc[i]);

    if (ret != 0) {
      return ret;
    }
  }

  return -EAGAIN;
}

// The 64-bin hash filter: the top 6 bits of the bit-reversed CRC-32 of the address
static uint32_t prv_hash_bin(const uint8_t addr[PBL_ETH_ADDR_LEN]) {
  uint32_t crc = UINT32_MAX;

  for (size_t i = 0U; i < PBL_ETH_ADDR_LEN; i++) {
    crc ^= addr[i];
    for (uint32_t b = 0U; b < 8U; b++) {
      crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
    }
  }

  crc = ~crc;

  uint32_t rev = 0U;
  for (uint32_t b = 0U; b < 32U; b++) {
    rev = (rev << 1) | ((crc >> b) & 1U);
  }

  return rev >> (32U - 6U);
}

static int prv_set_filter(const struct pbl_eth *eth, uint32_t flags,
                          const uint8_t (*mcast)[PBL_ETH_ADDR_LEN], size_t num_mcast) {
  const struct pbl_eth_dwmac *e = prv_from_eth(eth);
  uint32_t ht[2] = {0U, 0U};
  uint32_t pfr = 0U;

  if ((flags & PBL_ETH_FILTER_PROMISC) != 0U) {
    pfr |= DWMAC_MACPFR_PR;
  }
  if ((flags & PBL_ETH_FILTER_ALLMULTI) != 0U) {
    pfr |= DWMAC_MACPFR_PM;
  }

  for (size_t i = 0U; i < num_mcast; i++) {
    uint32_t bin = prv_hash_bin(mcast[i]);

    ht[bin / 32U] |= PBL_BIT(bin % 32U);
  }

  if (num_mcast > 0U) {
    pfr |= DWMAC_MACPFR_HMC;
  }

  prv_write(e->base, DWMAC_MACHT0R, ht[0]);
  prv_write(e->base, DWMAC_MACHT1R, ht[1]);
  prv_write(e->base, DWMAC_MACPFR, pfr);

  return 0;
}

void pbl_eth_dwmac__irq(const struct pbl_eth_dwmac *e) {
  uint32_t sr = prv_read(e->base, DWMAC_DMACSR) & DMACSR_HANDLED;

  prv_write(e->base, DWMAC_DMACSR, sr);

  if ((sr & DWMAC_DMACSR_FBE) != 0U) {
    e->state->bus_errors++;
  }

  if ((sr & (DWMAC_DMACSR_RI | DWMAC_DMACSR_RBU)) != 0U) {
    pbl_eth_report_rx(&e->eth);
  }

  if ((sr & DWMAC_DMACSR_TI) != 0U) {
    pbl_eth_report_tx(&e->eth);
  }
}

// Checksum insertion needs whole frames in the transmit FIFO, which store and forward keeps
const struct pbl_eth_ops pbl_eth_dwmac__ops = {
  .caps = PBL_ETH_CAP_TX_CSUM,
  .init = prv_init,
  .start = prv_start,
  .stop = prv_stop,
  .adjust_link = prv_adjust_link,
  .send = prv_send,
  .recv = prv_recv,
  .set_filter = prv_set_filter,
};

#define PBL_MDIO_DWMAC_DEFINE(sym, _name, _base, _clk, _pinctrl)                          \
  PBL_MDIO_STATE_DEFINE(sym);                                                             \
  static struct pbl_mdio_dwmac_state sym##_dwmac_state;                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_mdio_dwmac, struct pbl_mdio, mdio) {                \
    .mdio = PBL_MDIO_INIT(sym, _name, nullptr, &s_mdio_ops), .state = &sym##_dwmac_state, \
    .base = (_base), .clk = _clk, .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),           \
  }

#include PBL_DT_INSTANCES(snps_dwmac_mdio)
