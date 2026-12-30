/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "dwc2_regs.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/phy.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/regulator.h>
#include <pbl/drivers/usb/udc/driver.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_udc_dwc2, CONFIG_DRIVER_UDC_LOG_LEVEL);

// Endpoints in each direction the driver keeps state for, endpoint 0 included
#define MAX_EPS 9U

// Endpoint 0 takes packets of 64 bytes, and transfers a packet at a time: its transfer size
// registers are too narrow for more
#define EP0_MPS 64U

#define SETUP_LEN 8U

#define RESET_TIMEOUT_US 200000U
#define MODE_TIMEOUT_US  50000U
// An endpoint stops within a few packets, and is stopped with interrupts locked
#define EP_STOP_TIMEOUT_US 1000U

// The PHY clock stops, then the AHB clock, each taking effect within that long
#define CLOCK_GATE_US 5U

// Remote wakeup: the bus idle that long before, then resume signalled that long, within 1-15 ms
#define WAKEUP_IDLE_MS   5U
#define WAKEUP_RESUME_MS 10U

// Turnaround time, in PHY clocks: for the 60 MHz of a ULPI or 8-bit UTMI+ PHY, for the 30 MHz of
// a 16-bit UTMI+ PHY, and for full speed on a fast AHB
#define TRDT_HS     9U
#define TRDT_UTMI16 5U
#define TRDT_FS     6U

// Variants
#define DWC2_STM32 PBL_BIT(0)
// The PHY the controller takes is UTMI+, else ULPI
#define DWC2_UTMI PBL_BIT(1)
// The PHY the controller takes is the high-speed one embedded in the GD32
#define DWC2_GD32 PBL_BIT(2)

// PHYs: the internal full-speed one, or the external one the controller takes
enum prv_phy_type {
  PHY_FS,
  PHY_ULPI,
  PHY_UTMI,
  PHY_GD32_HS,
};

struct prv_ep {
  uint8_t *buf;
  size_t len;
  // Pushed to the FIFO for IN, received for OUT
  size_t done;
  // Where the packet endpoint 0 is armed for starts
  size_t pkt_start;
  // Room the controller was given for OUT
  size_t xfer;
  uint16_t mps;
  bool busy;
  // Queued while the clocks were gated, to start once they run
  bool deferred;
};

// With DMA, endpoint 0 moves its packets through buffers of the driver: three back-to-back setup
// packets, and a packet of a data stage
struct pbl_udc_dwc2_state {
  uint8_t setup[PBL_DCACHE_ROUND_UP(3U * SETUP_LEN)] PBL_ALIGNED(PBL_UDC_BUF_ALIGN);
  uint8_t ep0_buf[PBL_DCACHE_ROUND_UP(EP0_MPS)] PBL_ALIGNED(PBL_UDC_BUF_ALIGN);
  struct prv_ep in[MAX_EPS];
  struct prv_ep out[MAX_EPS];
  bool dma;
  // Endpoint 0 OUT is halted on a core that cannot stall it: its packets are dropped
  bool ep0_sink;
  bool suspended;
  // Enumerated since the last reset; suspended, the PHY clock stopped and the AHB clock gated
  bool enumerated;
  bool gated;
  uint64_t suspend_ms;
  // The core is up: with a PHY that senses VBUS, only while VBUS is present
  bool powered;
  bool utmi16;
  struct pbl_mutex vbus_lock;
  struct pbl_phy_listener phy_listener;
  const struct pbl_udc_dwc2 *dwc2;
};

struct pbl_udc_dwc2 {
  struct pbl_udc udc;
  uintptr_t base;
  pbl_irq_t irq;
  uint32_t quirks;
  struct pbl_clk clk;
  // An external PHY, which the controller then drives at high speed, or NULL for the internal
  // full-speed one
  const struct pbl_phy *phy;
  const struct pbl_regulator *supply;
  const struct pbl_pinctrl *pinctrl;
  // FIFO sizes, in 32-bit words: the shared receive FIFO, then each IN endpoint's
  uint16_t rx_fifo;
  uint16_t tx_fifo[MAX_EPS];
  struct pbl_udc_dwc2_state *state;
};

static const struct pbl_udc_dwc2 *prv_dwc2(const struct pbl_udc *udc) {
  return PBL_CONTAINER_OF(udc, const struct pbl_udc_dwc2, udc);
}

static inline uint32_t prv_getreg(const struct pbl_udc_dwc2 *d, uint32_t offset) {
  return pbl_readl(d->base + offset);
}

static inline void prv_putreg(const struct pbl_udc_dwc2 *d, uint32_t offset, uint32_t value) {
  pbl_writel(value, d->base + offset);
}

static inline void prv_modify(const struct pbl_udc_dwc2 *d, uint32_t offset, uint32_t clear,
                              uint32_t set) {
  pbl_modifyl(clear, set, d->base + offset);
}

static int prv_wait(const struct pbl_udc_dwc2 *d, uint32_t offset, uint32_t bits, bool set,
                    uint32_t timeout_us) {
  return PBL_POLL_BUSY_US(((prv_getreg(d, offset) & bits) == bits) == set, 1U, timeout_us);
}

static int prv_core_reset(const struct pbl_udc_dwc2 *d) {
  int ret;

  ret = prv_wait(d, DWC2_GRSTCTL, GRSTCTL_AHBIDL, true, RESET_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  prv_modify(d, DWC2_GRSTCTL, 0U, GRSTCTL_CSRST);

  // From release 4.20a, the reset bit stays set, and the done bit, which writing 1 clears, tells
  // the end: wait for either, as the release in GSNPSID may read 0
  ret = PBL_POLL_BUSY_US(
      (prv_getreg(d, DWC2_GRSTCTL) & (GRSTCTL_CSRST | GRSTCTL_CSRSTDONE)) != GRSTCTL_CSRST, 1U,
      RESET_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }
  prv_modify(d, DWC2_GRSTCTL, GRSTCTL_CSRST, 0U);

  return 0;
}

static enum prv_phy_type prv_phy_type(const struct pbl_udc_dwc2 *d) {
  if (d->phy == nullptr) {
    return PHY_FS;
  }

  if ((d->quirks & DWC2_GD32) != 0U) {
    return PHY_GD32_HS;
  }

  return (d->quirks & DWC2_UTMI) != 0U ? PHY_UTMI : PHY_ULPI;
}

static void prv_flush_tx(const struct pbl_udc_dwc2 *d, uint32_t fifo) {
  prv_putreg(d, DWC2_GRSTCTL, GRSTCTL_TXFFLSH | PBL_FIELD_PREP(GRSTCTL_TXFNUM_MASK, fifo));
  (void)prv_wait(d, DWC2_GRSTCTL, GRSTCTL_TXFFLSH, false, RESET_TIMEOUT_US);
}

static void prv_flush_rx(const struct pbl_udc_dwc2 *d) {
  prv_putreg(d, DWC2_GRSTCTL, GRSTCTL_RXFFLSH);
  (void)prv_wait(d, DWC2_GRSTCTL, GRSTCTL_RXFFLSH, false, RESET_TIMEOUT_US);
}

// Endpoint 0 always takes up to three back-to-back setup packets; with DMA, only while enabled,
// which a transfer queued on it already does
static void prv_ep0_arm_setup(const struct pbl_udc_dwc2 *d) {
  if (d->state->dma && (prv_getreg(d, DWC2_DOEPCTL(0U)) & DEPCTL_EPENA) != 0U) {
    return;
  }

  prv_putreg(d, DWC2_DOEPTSIZ(0U),
             PBL_FIELD_PREP(DOEPTSIZ_STUPCNT_MASK, 3U) | PBL_FIELD_PREP(DEPTSIZ_PKTCNT_MASK, 1U) |
                 PBL_FIELD_PREP(DEPTSIZ_XFRSIZ_MASK, 3U * SETUP_LEN));
  if (d->state->dma) {
    prv_putreg(d, DWC2_DOEPDMA(0U), (uint32_t)(uintptr_t)d->state->setup);
    prv_modify(d, DWC2_DOEPCTL(0U), 0U, DEPCTL_EPENA | DEPCTL_USBAEP);
  }
}

static bool prv_holds(const uint8_t *buf, size_t len, uintptr_t pkt) {
  return pkt >= (uintptr_t)buf && pkt + SETUP_LEN <= (uintptr_t)buf + len;
}

// The last setup packet, which DMA wrote just before where it now points, in either buffer of
// endpoint 0
static const uint8_t *prv_dma_setup(const struct pbl_udc_dwc2 *d) {
  struct pbl_udc_dwc2_state *st = d->state;
  uintptr_t pkt = prv_getreg(d, DWC2_DOEPDMA(0U)) - SETUP_LEN;

  if (!prv_holds(st->setup, sizeof(st->setup), pkt) &&
      !prv_holds(st->ep0_buf, sizeof(st->ep0_buf), pkt)) {
    pkt = (uintptr_t)st->setup;
  }
  pbl_dcache_invalidate_range((void *)pkt, SETUP_LEN);

  return (const uint8_t *)pkt;
}

// The transfer size of endpoint 0 OUT takes one packet: a data stage is received a packet at a
// time
static void prv_ep0_arm_out(const struct pbl_udc_dwc2 *d) {
  struct prv_ep *ep = &d->state->out[0];

  ep->pkt_start = ep->done;
  ep->xfer = ep->mps;
  if (d->state->dma) {
    pbl_dcache_invalidate_range(d->state->ep0_buf, sizeof(d->state->ep0_buf));
    prv_putreg(d, DWC2_DOEPDMA(0U), (uint32_t)(uintptr_t)d->state->ep0_buf);
  }
  prv_putreg(d, DWC2_DOEPTSIZ(0U),
             PBL_FIELD_PREP(DOEPTSIZ_STUPCNT_MASK, 3U) | PBL_FIELD_PREP(DEPTSIZ_PKTCNT_MASK, 1U) |
                 PBL_FIELD_PREP(DEPTSIZ_XFRSIZ_MASK, ep->mps));
  prv_modify(d, DWC2_DOEPCTL(0U), DEPCTL_STALL, DEPCTL_CNAK | DEPCTL_EPENA);
}

// A packet of a data stage that is dropped
static void prv_ep0_arm_sink(const struct pbl_udc_dwc2 *d) {
  prv_putreg(d, DWC2_DOEPTSIZ(0U),
             PBL_FIELD_PREP(DOEPTSIZ_STUPCNT_MASK, 3U) | PBL_FIELD_PREP(DEPTSIZ_PKTCNT_MASK, 1U) |
                 PBL_FIELD_PREP(DEPTSIZ_XFRSIZ_MASK, d->state->out[0].mps));
  prv_modify(d, DWC2_DOEPCTL(0U), DEPCTL_STALL, DEPCTL_CNAK | DEPCTL_EPENA);
}

// Endpoint 0 IN, likewise, sends a packet at a time, or the zero-length packet of an empty
// transfer
static void prv_ep0_arm_in(const struct pbl_udc_dwc2 *d) {
  struct prv_ep *ep = &d->state->in[0];
  size_t chunk = PBL_MIN(ep->len - ep->done, (size_t)ep->mps);

  ep->pkt_start = ep->done;
  // With DMA, the packet is the driver's to send at once
  if (d->state->dma) {
    if (chunk != 0U) {
      memcpy(d->state->ep0_buf, &ep->buf[ep->done], chunk);
    }
    pbl_dcache_flush_range(d->state->ep0_buf, chunk);
    prv_putreg(d, DWC2_DIEPDMA(0U), (uint32_t)(uintptr_t)d->state->ep0_buf);
    ep->done += chunk;
  }
  prv_putreg(d, DWC2_DIEPTSIZ(0U),
             PBL_FIELD_PREP(DEPTSIZ_PKTCNT_MASK, 1U) | PBL_FIELD_PREP(DEPTSIZ_XFRSIZ_MASK, chunk));
  prv_modify(d, DWC2_DIEPCTL(0U), DEPCTL_STALL, DEPCTL_CNAK | DEPCTL_EPENA);
  if (chunk != 0U && !d->state->dma) {
    prv_modify(d, DWC2_DIEPEMPMSK, 0U, PBL_BIT(0U));
  }
}

static void prv_read_fifo(const struct pbl_udc_dwc2 *d, uint8_t *buf, size_t len, size_t keep) {
  for (size_t i = 0U; i < len; i += sizeof(uint32_t)) {
    uint32_t word = pbl_cpu_to_le32(prv_getreg(d, DWC2_FIFO(0U)));
    size_t n = PBL_MIN(len - i, sizeof(uint32_t));

    if (i < keep) {
      memcpy(&buf[i], &word, PBL_MIN(n, keep - i));
    }
  }
}

// What fits of the transfer goes to the FIFO, a packet at a time
static void prv_tx_fill(const struct pbl_udc_dwc2 *d, uint8_t n) {
  struct prv_ep *ep = &d->state->in[n];
  size_t end = n == 0U ? PBL_MIN(ep->len, ep->pkt_start + ep->mps) : ep->len;

  while (ep->done < end) {
    size_t chunk = PBL_MIN(end - ep->done, (size_t)ep->mps);
    size_t words = PBL_DIV_ROUND_UP(chunk, 4U);

    if (PBL_FIELD_GET(DTXFSTS_INEPTFSAV_MASK, prv_getreg(d, DWC2_DTXFSTS(n))) < words) {
      return;
    }

    for (size_t i = 0U; i < chunk; i += sizeof(uint32_t)) {
      uint32_t word = 0U;

      memcpy(&word, &ep->buf[ep->done + i], PBL_MIN(chunk - i, sizeof(uint32_t)));
      prv_putreg(d, DWC2_FIFO(n), pbl_le32_to_cpu(word));
    }
    ep->done += chunk;
  }

  prv_modify(d, DWC2_DIEPEMPMSK, PBL_BIT(n), 0U);
}

static void prv_rx(const struct pbl_udc_dwc2 *d) {
  while ((prv_getreg(d, DWC2_GINTSTS) & GINT_RXFLVL) != 0U) {
    uint32_t sts = prv_getreg(d, DWC2_GRXSTSP);
    uint8_t n = (uint8_t)PBL_FIELD_GET(GRXSTSP_EPNUM_MASK, sts);
    size_t len = PBL_FIELD_GET(GRXSTSP_BCNT_MASK, sts);
    struct prv_ep *ep = &d->state->out[n];

    switch (PBL_FIELD_GET(GRXSTSP_PKTSTS_MASK, sts)) {
      case GRXSTSP_PKTSTS_SETUP:
        prv_read_fifo(d, d->state->setup, len, SETUP_LEN);
        break;
      case GRXSTSP_PKTSTS_OUT: {
        size_t room = ep->busy ? ep->len - ep->done : 0U;

        prv_read_fifo(d, ep->busy ? &ep->buf[ep->done] : nullptr, len, room);
        ep->done += PBL_MIN(len, room);
        break;
      }
      default:
        break;
    }
  }
}

static void prv_done(const struct pbl_udc_dwc2 *d, uint8_t addr, struct prv_ep *ep, int ret) {
  ep->busy = false;
  ep->deferred = false;
  pbl_udc_xfer_done(&d->udc, addr, ret);
}

static void prv_setup(const struct pbl_udc_dwc2 *d) {
  uint8_t setup[SETUP_LEN];

  if (!d->state->dma) {
    prv_ep0_arm_setup(d);
    pbl_udc_event(&d->udc, PBL_UDC_EVENT_SETUP, d->state->setup);
    return;
  }

  memcpy(setup, prv_dma_setup(d), sizeof(setup));
  // A setup packet ends the control transfer under way, the status stage the stack waits for too
  if (d->state->out[0].busy) {
    prv_done(d, 0U, &d->state->out[0], -ECONNRESET);
  }
  pbl_udc_event(&d->udc, PBL_UDC_EVENT_SETUP, setup);
  prv_ep0_arm_setup(d);
}

// What DMA wrote: endpoint 0's packet is copied from the driver's buffer
static void prv_dma_out_done(const struct pbl_udc_dwc2 *d, uint8_t n) {
  struct prv_ep *ep = &d->state->out[n];
  size_t left = PBL_FIELD_GET(DEPTSIZ_XFRSIZ_MASK, prv_getreg(d, DWC2_DOEPTSIZ(n)));
  size_t got = PBL_MIN(ep->xfer - left, ep->len - ep->done);

  if (got == 0U) {
    return;
  }

  if (n == 0U) {
    pbl_dcache_invalidate_range(d->state->ep0_buf, sizeof(d->state->ep0_buf));
    memcpy(&ep->buf[ep->done], d->state->ep0_buf, got);
  } else {
    pbl_dcache_invalidate_range(ep->buf, PBL_DCACHE_ROUND_UP(got));
  }
  ep->done += got;
}

static void prv_oep(const struct pbl_udc_dwc2 *d) {
  uint32_t daint = prv_getreg(d, DWC2_DAINT) & prv_getreg(d, DWC2_DAINTMSK);

  for (uint8_t n = 0U; n < d->udc.num_eps; n++) {
    struct prv_ep *ep = &d->state->out[n];
    uint32_t sts;
    bool setup;

    if ((daint & DAINT_OUT(n)) == 0U) {
      continue;
    }

    sts = prv_getreg(d, DWC2_DOEPINT(n));
    prv_putreg(d, DWC2_DOEPINT(n), sts);

    // With DMA, a setup packet ends the transfer endpoint 0 is armed with (XFRC with STPKTRX)
    // before the setup stage is done (STUP): until then it lies where the DMA address points, so
    // the transfer is not done, nor the endpoint armed again
    setup = d->state->dma && n == 0U && (sts & (DOEPINT_STUP | DOEPINT_STPKTRX)) != 0U;

    if ((sts & DEPINT_XFRC) != 0U && ep->busy && !setup) {
      if (d->state->dma) {
        prv_dma_out_done(d, n);
      }
      // A full packet of endpoint 0 with more to come: the next one
      if (n == 0U && ep->done < ep->len && ep->done - ep->pkt_start == ep->mps) {
        prv_ep0_arm_out(d);
      } else {
        prv_done(d, n, ep, (int)ep->done);
      }
    }

    if (n == 0U && (sts & DOEPINT_STUP) != 0U) {
      d->state->ep0_sink = false;
      prv_setup(d);
    } else if (n == 0U && (sts & DEPINT_XFRC) != 0U && d->state->ep0_sink && !ep->busy) {
      prv_ep0_arm_sink(d);
    } else if (n == 0U && d->state->dma && (sts & DEPINT_XFRC) != 0U && !setup) {
      prv_ep0_arm_setup(d);
    }
  }
}

static void prv_iep(const struct pbl_udc_dwc2 *d) {
  uint32_t daint = prv_getreg(d, DWC2_DAINT) & prv_getreg(d, DWC2_DAINTMSK);
  uint32_t empty = prv_getreg(d, DWC2_DIEPEMPMSK);

  for (uint8_t n = 0U; n < d->udc.num_eps; n++) {
    struct prv_ep *ep = &d->state->in[n];
    uint32_t sts;

    if ((daint & DAINT_IN(n)) == 0U) {
      continue;
    }

    sts = prv_getreg(d, DWC2_DIEPINT(n));
    if ((sts & DIEPINT_TXFE) != 0U && (empty & PBL_BIT(n)) != 0U) {
      prv_tx_fill(d, n);
    }

    if ((sts & DEPINT_XFRC) != 0U) {
      prv_putreg(d, DWC2_DIEPINT(n), DEPINT_XFRC);
      if (n == 0U && ep->busy && ep->done < ep->len) {
        prv_ep0_arm_in(d);
      } else if (ep->busy) {
        prv_done(d, n | PBL_UDC_EP_IN, ep, (int)ep->len);
      }
      if (n == 0U && d->state->dma) {
        prv_ep0_arm_setup(d);
      }
    }
  }
}

// The host reset the bus: every endpoint but endpoint 0 is gone, and endpoint 0 waits for setup
static void prv_bus_reset(const struct pbl_udc_dwc2 *d) {
  d->state->suspended = false;
  d->state->enumerated = false;
  d->state->ep0_sink = false;
  prv_flush_tx(d, GRSTCTL_TXFNUM_ALL);

  for (uint8_t n = 0U; n < d->udc.num_eps; n++) {
    prv_putreg(d, DWC2_DIEPINT(n), UINT32_MAX);
    prv_putreg(d, DWC2_DOEPINT(n), UINT32_MAX);
    prv_modify(d, DWC2_DOEPCTL(n), 0U, DEPCTL_SNAK);
    if (n != 0U) {
      prv_modify(d, DWC2_DIEPCTL(n), DEPCTL_USBAEP, 0U);
      prv_modify(d, DWC2_DOEPCTL(n), DEPCTL_USBAEP, 0U);
      d->state->in[n].mps = 0U;
      d->state->out[n].mps = 0U;
    }
    if (d->state->in[n].busy) {
      prv_done(d, n | PBL_UDC_EP_IN, &d->state->in[n], -ECONNRESET);
    }
    if (d->state->out[n].busy) {
      prv_done(d, n, &d->state->out[n], -ECONNRESET);
    }
  }

  prv_putreg(d, DWC2_DAINTMSK, DAINT_IN(0U) | DAINT_OUT(0U));
  prv_putreg(d, DWC2_DOEPMSK, DEPINT_XFRC | DOEPINT_STUP);
  prv_putreg(d, DWC2_DIEPMSK, DEPINT_XFRC);
  prv_putreg(d, DWC2_DIEPEMPMSK, 0U);
  prv_modify(d, DWC2_DCFG, DCFG_DAD_MASK, 0U);

  d->state->in[0].mps = EP0_MPS;
  d->state->out[0].mps = EP0_MPS;
  prv_ep0_arm_setup(d);

  pbl_udc_event(&d->udc, PBL_UDC_EVENT_RESET, nullptr);
}

static enum pbl_udc_speed prv_speed(const struct pbl_udc *udc) {
  const struct pbl_udc_dwc2 *d = prv_dwc2(udc);

  return PBL_FIELD_GET(DSTS_ENUMSPD_MASK, prv_getreg(d, DWC2_DSTS)) == DSTS_ENUMSPD_HS
             ? PBL_UDC_SPEED_HIGH
             : PBL_UDC_SPEED_FULL;
}

static void prv_enum_done(const struct pbl_udc_dwc2 *d) {
  bool high = prv_speed(&d->udc) == PBL_UDC_SPEED_HIGH;
  uint32_t trdt = d->state->utmi16 ? TRDT_UTMI16 : (high ? TRDT_HS : TRDT_FS);

  prv_modify(d, DWC2_DIEPCTL(0U), DEPCTL_MPSIZ_MASK, DEPCTL_EP0_MPS_64);
  prv_modify(d, DWC2_GUSBCFG, GUSBCFG_TRDT_MASK, PBL_FIELD_PREP(GUSBCFG_TRDT_MASK, trdt));
  prv_modify(d, DWC2_DCTL, 0U, DCTL_CGINAK);

  d->state->enumerated = true;
  pbl_udc_event(&d->udc, PBL_UDC_EVENT_ENUMERATED, nullptr);
}

// The bus suspended: the PHY clock stopped, which suspends the PHY, then the AHB clock gated, as
// the wakeup logic runs on
static void prv_gate(const struct pbl_udc_dwc2 *d) {
  prv_modify(d, DWC2_PCGCCTL, 0U, PCGCCTL_STOPPCLK);
  pbl_busy_wait_us(CLOCK_GATE_US);
  prv_modify(d, DWC2_PCGCCTL, 0U, PCGCCTL_GATEHCLK);
  pbl_busy_wait_us(CLOCK_GATE_US);
  d->state->gated = true;
}

static void prv_ep_start(const struct pbl_udc_dwc2 *d, uint8_t n, bool in);

// The clocks back, in the reverse order, as the bus resumes or resets, for a remote wakeup, or
// for the core to be used; the transfers queued meanwhile start, but at a reset, which ends them
static void prv_ungate(const struct pbl_udc_dwc2 *d, bool start) {
  struct pbl_udc_dwc2_state *st = d->state;

  if (!st->gated) {
    return;
  }

  prv_modify(d, DWC2_PCGCCTL, PCGCCTL_GATEHCLK, 0U);
  pbl_busy_wait_us(CLOCK_GATE_US);
  prv_modify(d, DWC2_PCGCCTL, PCGCCTL_STOPPCLK, 0U);
  pbl_busy_wait_us(CLOCK_GATE_US);
  st->gated = false;

  for (uint8_t n = 0U; n < d->udc.num_eps; n++) {
    for (int dir = 0; dir < 2; dir++) {
      struct prv_ep *ep = dir != 0 ? &st->in[n] : &st->out[n];

      if (ep->deferred) {
        ep->deferred = false;
        if (start) {
          prv_ep_start(d, n, dir != 0);
        }
      }
    }
  }
}

static void prv_isr(const struct pbl_udc_dwc2 *d) {
  uint32_t sts = prv_getreg(d, DWC2_GINTSTS) & prv_getreg(d, DWC2_GINTMSK);

  // A reset detected while gated comes as RESETDET, then as USBRST once the clocks run
  if ((sts & (GINT_WKUINT | GINT_USBRST | GINT_RESETDET)) != 0U) {
    prv_putreg(d, DWC2_GINTSTS, GINT_RESETDET);
    prv_ungate(d, (sts & (GINT_USBRST | GINT_RESETDET)) == 0U);
  }

  if ((sts & GINT_USBRST) != 0U) {
    prv_putreg(d, DWC2_GINTSTS, GINT_USBRST);
    prv_bus_reset(d);
  }

  if ((sts & GINT_ENUMDNE) != 0U) {
    prv_putreg(d, DWC2_GINTSTS, GINT_ENUMDNE);
    prv_enum_done(d);
  }

  if ((sts & GINT_USBSUSP) != 0U) {
    prv_putreg(d, DWC2_GINTSTS, GINT_USBSUSP);
    d->state->suspended = true;
    d->state->suspend_ms = pbl_uptime_ms();
    pbl_udc_event(&d->udc, PBL_UDC_EVENT_SUSPEND, nullptr);
    // Not before enumeration, as the bus idles before the first reset
    if (d->state->enumerated && (prv_getreg(d, DWC2_DSTS) & DSTS_SUSPSTS) != 0U) {
      prv_gate(d);
    }
  }

  if ((sts & GINT_WKUINT) != 0U) {
    prv_putreg(d, DWC2_GINTSTS, GINT_WKUINT);
    d->state->suspended = false;
    pbl_udc_event(&d->udc, PBL_UDC_EVENT_RESUME, nullptr);
  }

  if ((sts & GINT_RXFLVL) != 0U) {
    prv_rx(d);
  }

  if ((sts & GINT_OEPINT) != 0U) {
    prv_oep(d);
  }

  if ((sts & GINT_IEPINT) != 0U) {
    prv_iep(d);
  }
}

static int prv_set_address(const struct pbl_udc *udc, uint8_t addr) {
  const struct pbl_udc_dwc2 *d = prv_dwc2(udc);

  pbl_irq_lock();
  if (!d->state->powered) {
    pbl_irq_unlock();
    return -ENOTCONN;
  }
  prv_ungate(d, true);
  prv_modify(d, DWC2_DCFG, DCFG_DAD_MASK, PBL_FIELD_PREP(DCFG_DAD_MASK, addr));
  pbl_irq_unlock();

  return 0;
}

static int prv_ep_enable(const struct pbl_udc *udc, uint8_t addr, enum pbl_udc_ep_type type,
                         uint16_t mps) {
  const struct pbl_udc_dwc2 *d = prv_dwc2(udc);
  uint8_t n = addr & ~PBL_UDC_EP_IN;
  bool in = (addr & PBL_UDC_EP_IN) != 0U;
  uint32_t ctl;

  if (n >= MAX_EPS || n >= d->udc.num_eps) {
    return -EINVAL;
  }

  // The FIFO of an IN endpoint takes a whole packet
  if (in && mps > d->tx_fifo[n] * sizeof(uint32_t)) {
    return -EINVAL;
  }

  if (in) {
    d->state->in[n].mps = mps;
  } else {
    d->state->out[n].mps = mps;
  }

  // Endpoint 0 is the driver's
  if (n == 0U) {
    return 0;
  }

  ctl = PBL_FIELD_PREP(DEPCTL_MPSIZ_MASK, mps) | PBL_FIELD_PREP(DEPCTL_EPTYP_MASK, type) |
        DEPCTL_SD0PID | DEPCTL_USBAEP | DEPCTL_SNAK;

  pbl_irq_lock();
  if (!d->state->powered) {
    pbl_irq_unlock();
    return -ENOTCONN;
  }
  prv_ungate(d, true);
  if (in) {
    prv_putreg(d, DWC2_DIEPCTL(n), ctl | PBL_FIELD_PREP(DEPCTL_TXFNUM_MASK, n));
    prv_modify(d, DWC2_DAINTMSK, 0U, DAINT_IN(n));
  } else {
    prv_putreg(d, DWC2_DOEPCTL(n), ctl);
    prv_modify(d, DWC2_DAINTMSK, 0U, DAINT_OUT(n));
  }
  pbl_irq_unlock();

  return 0;
}

// An IN endpoint is NAKed, then disabled
static void prv_stop_in(const struct pbl_udc_dwc2 *d, uint8_t n) {
  prv_modify(d, DWC2_DIEPCTL(n), 0U, DEPCTL_SNAK);
  (void)prv_wait(d, DWC2_DIEPINT(n), DIEPINT_INEPNE, true, EP_STOP_TIMEOUT_US);
  prv_modify(d, DWC2_DIEPCTL(n), 0U, DEPCTL_SNAK | DEPCTL_EPDIS);
  (void)prv_wait(d, DWC2_DIEPINT(n), DEPINT_EPDIS, true, EP_STOP_TIMEOUT_US);
  prv_putreg(d, DWC2_DIEPINT(n), DIEPINT_INEPNE | DEPINT_EPDIS);
}

// The global OUT NAK takes effect once what the receive FIFO holds is read out, by DMA or here
static bool prv_out_nak_effective(const struct pbl_udc_dwc2 *d) {
  if (!d->state->dma) {
    prv_rx(d);
  }

  return (prv_getreg(d, DWC2_GINTSTS) & GINT_GONAKEFF) != 0U;
}

// OUT endpoints are disabled under the global OUT NAK
static void prv_stop_out(const struct pbl_udc_dwc2 *d, uint8_t n) {
  prv_modify(d, DWC2_DCTL, 0U, DCTL_SGONAK);
  (void)PBL_POLL_BUSY_US(prv_out_nak_effective(d), 1U, EP_STOP_TIMEOUT_US);
  prv_modify(d, DWC2_DOEPCTL(n), 0U, DEPCTL_SNAK | DEPCTL_EPDIS);
  (void)prv_wait(d, DWC2_DOEPINT(n), DEPINT_EPDIS, true, EP_STOP_TIMEOUT_US);
  prv_putreg(d, DWC2_DOEPINT(n), DEPINT_EPDIS);
  prv_modify(d, DWC2_DCTL, 0U, DCTL_CGONAK);
}

static int prv_ep_disable(const struct pbl_udc *udc, uint8_t addr) {
  const struct pbl_udc_dwc2 *d = prv_dwc2(udc);
  uint8_t n = addr & ~PBL_UDC_EP_IN;
  bool in = (addr & PBL_UDC_EP_IN) != 0U;
  uint32_t ctl = in ? DWC2_DIEPCTL(n) : DWC2_DOEPCTL(n);
  struct prv_ep *ep = in ? &d->state->in[n] : &d->state->out[n];

  pbl_irq_lock();
  if (d->state->powered) {
    prv_ungate(d, true);
    if ((prv_getreg(d, ctl) & DEPCTL_EPENA) != 0U) {
      if (in) {
        prv_stop_in(d, n);
      } else {
        prv_stop_out(d, n);
      }
    }
    if (in) {
      prv_flush_tx(d, n);
      prv_modify(d, DWC2_DIEPEMPMSK, PBL_BIT(n), 0U);
    }
    if (n != 0U) {
      prv_modify(d, ctl, DEPCTL_USBAEP, 0U);
      prv_modify(d, DWC2_DAINTMSK, in ? DAINT_IN(n) : DAINT_OUT(n), 0U);
    }
  }
  if (n != 0U) {
    ep->mps = 0U;
  }
  if (ep->busy) {
    prv_done(d, addr, ep, -ECONNABORTED);
  }
  pbl_irq_unlock();

  return 0;
}

static int prv_ep_set_halt(const struct pbl_udc *udc, uint8_t addr, bool halt) {
  const struct pbl_udc_dwc2 *d = prv_dwc2(udc);
  uint8_t n = addr & ~PBL_UDC_EP_IN;
  uint32_t ctl = (addr & PBL_UDC_EP_IN) != 0U ? DWC2_DIEPCTL(n) : DWC2_DOEPCTL(n);

  pbl_irq_lock();
  if (!d->state->powered) {
    pbl_irq_unlock();
    return -ENOTCONN;
  }
  prv_ungate(d, true);
  if (halt && addr == 0U && (d->quirks & DWC2_GD32) != 0U) {
    // The GD32 cores NAK the data stage of a control write they are to stall, for ever: it is
    // taken and dropped, and the status stage, on the IN endpoint, stalls
    d->state->ep0_sink = true;
    prv_ep0_arm_sink(d);
  } else if (halt) {
    prv_modify(d, ctl, 0U, DEPCTL_STALL);
  } else {
    prv_modify(d, ctl, DEPCTL_STALL, n != 0U ? DEPCTL_SD0PID : 0U);
  }
  pbl_irq_unlock();

  return 0;
}

// The other endpoints DMA to and from the buffers queued on them
static void prv_dma_start(const struct pbl_udc_dwc2 *d, uint8_t n, bool in) {
  struct prv_ep *ep = in ? &d->state->in[n] : &d->state->out[n];
  uint8_t *buf = ep->len != 0U ? ep->buf : d->state->ep0_buf;

  if (in) {
    pbl_dcache_flush_range(buf, ep->len);
    prv_putreg(d, DWC2_DIEPDMA(n), (uint32_t)(uintptr_t)buf);
  } else {
    pbl_dcache_invalidate_range(buf, ep->len);
    prv_putreg(d, DWC2_DOEPDMA(n), (uint32_t)(uintptr_t)buf);
  }
}

// The transfer queued on an endpoint handed to the controller
static void prv_ep_start(const struct pbl_udc_dwc2 *d, uint8_t n, bool in) {
  struct prv_ep *ep = in ? &d->state->in[n] : &d->state->out[n];
  uint32_t pkts = (uint32_t)(ep->xfer / ep->mps);

  if (d->state->dma && n != 0U) {
    prv_dma_start(d, n, in);
  }

  if (in && n == 0U) {
    prv_ep0_arm_in(d);
  } else if (in) {
    prv_putreg(
        d, DWC2_DIEPTSIZ(n),
        PBL_FIELD_PREP(DEPTSIZ_PKTCNT_MASK, pkts) | PBL_FIELD_PREP(DEPTSIZ_XFRSIZ_MASK, ep->len));
    // A halt the host set stays until it clears it
    prv_modify(d, DWC2_DIEPCTL(n), 0U, DEPCTL_CNAK | DEPCTL_EPENA);
    if (ep->len != 0U && !d->state->dma) {
      prv_modify(d, DWC2_DIEPEMPMSK, 0U, PBL_BIT(n));
    }
  } else if (n == 0U) {
    prv_ep0_arm_out(d);
  } else {
    prv_putreg(
        d, DWC2_DOEPTSIZ(n),
        PBL_FIELD_PREP(DEPTSIZ_PKTCNT_MASK, pkts) | PBL_FIELD_PREP(DEPTSIZ_XFRSIZ_MASK, ep->xfer));
    prv_modify(d, DWC2_DOEPCTL(n), 0U, DEPCTL_CNAK | DEPCTL_EPENA);
  }
}

static int prv_ep_queue(const struct pbl_udc *udc, uint8_t addr, void *buf, size_t len) {
  const struct pbl_udc_dwc2 *d = prv_dwc2(udc);
  uint8_t n = addr & ~PBL_UDC_EP_IN;
  bool in = (addr & PBL_UDC_EP_IN) != 0U;
  struct prv_ep *ep = in ? &d->state->in[n] : &d->state->out[n];
  uint32_t pkts;
  int ret = 0;

  if (n >= MAX_EPS || ep->mps == 0U) {
    return -EINVAL;
  }

  pkts = len == 0U ? 1U : (uint32_t)PBL_DIV_ROUND_UP(len, ep->mps);
  if (pkts > PBL_FIELD_GET(DEPTSIZ_PKTCNT_MASK, UINT32_MAX)) {
    return -EINVAL;
  }

  if (d->state->dma && n != 0U &&
      ((uintptr_t)buf % PBL_UDC_BUF_ALIGN != 0U || (!in && (len == 0U || len % ep->mps != 0U)))) {
    return -EINVAL;
  }

  pbl_irq_lock();
  if (!d->state->powered) {
    ret = -ENOTCONN;
  } else if (ep->busy) {
    ret = -EBUSY;
  } else {
    ep->buf = buf;
    ep->len = len;
    ep->done = 0U;
    ep->xfer = pkts * ep->mps;
    ep->busy = true;

    if (d->state->gated) {
      ep->deferred = true;
    } else {
      prv_ep_start(d, n, in);
    }
  }
  pbl_irq_unlock();

  return ret;
}

static int prv_enable(const struct pbl_udc *udc) {
  const struct pbl_udc_dwc2 *d = prv_dwc2(udc);

  if (!d->state->powered) {
    return -ENOTCONN;
  }

  prv_modify(d, DWC2_DCTL, DCTL_SDIS, 0U);

  return 0;
}

static int prv_disable(const struct pbl_udc *udc) {
  const struct pbl_udc_dwc2 *d = prv_dwc2(udc);

  pbl_irq_lock();
  if (d->state->powered) {
    prv_ungate(d, true);
    prv_modify(d, DWC2_DCTL, 0U, DCTL_SDIS);
  }
  pbl_irq_unlock();

  return 0;
}

// The embedded PHY of the GD32 selected, and its transceiver powered
static void prv_gd32_phy_select(const struct pbl_udc_dwc2 *d) {
  prv_modify(d, DWC2_GUSBCFG, GUSBCFG_PHYSEL, GD32_GUSBCFG_EMBPHY_HS);
  prv_putreg(d, DWC2_GGPIO, STM32_GCCFG_PWRDWN);
}

// The PHY, then a core reset, then device mode, forced, with the session taken as valid: the
// cores of the STM32 sense no VBUS here, and a PHY that senses VBUS powers the core only while
// it is present
static int prv_core_init(const struct pbl_udc_dwc2 *d) {
  struct pbl_udc_dwc2_state *st = d->state;
  int ret;

  switch (prv_phy_type(d)) {
    case PHY_ULPI:
      if ((d->quirks & DWC2_STM32) != 0U) {
        prv_modify(d, DWC2_GGPIO, STM32_GCCFG_PWRDWN, 0U);
      }
      prv_modify(d, DWC2_GUSBCFG,
                 GUSBCFG_TSDPS | GUSBCFG_ULPIFSLS | GUSBCFG_PHYSEL | GUSBCFG_ULPIEVBUSD |
                     GUSBCFG_ULPIEVBUSI,
                 0U);
      break;
    case PHY_UTMI:
      st->utmi16 =
          PBL_FIELD_GET(GHWCFG4_UTMIWIDTH_MASK, prv_getreg(d, DWC2_GHWCFG4)) != GHWCFG4_UTMIWIDTH_8;
      prv_modify(d, DWC2_GUSBCFG, GUSBCFG_PHYSEL | GUSBCFG_ULPISEL | GUSBCFG_PHYIF16,
                 st->utmi16 ? GUSBCFG_PHYIF16 : 0U);
      break;
    case PHY_GD32_HS:
      prv_gd32_phy_select(d);
      break;
    case PHY_FS:
    default:
      prv_modify(d, DWC2_GUSBCFG, 0U, GUSBCFG_PHYSEL);
      break;
  }

  ret = prv_core_reset(d);
  if (ret != 0) {
    return ret;
  }

  if (d->phy == nullptr && (d->quirks & DWC2_STM32) != 0U) {
    prv_modify(d, DWC2_GGPIO, 0U, STM32_GCCFG_PWRDWN);
  } else if (prv_phy_type(d) == PHY_GD32_HS) {
    prv_gd32_phy_select(d);
  }

  prv_modify(d, DWC2_GUSBCFG, GUSBCFG_FHMOD, GUSBCFG_FDMOD);
  ret = prv_wait(d, DWC2_GINTSTS, GINT_CMOD, false, MODE_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  if ((d->quirks & DWC2_STM32) != 0U) {
    prv_modify(d, DWC2_GGPIO, STM32_GCCFG_VBDEN, 0U);
  }
  prv_modify(d, DWC2_GOTGCTL, 0U, GOTGCTL_BVALOEN | GOTGCTL_BVALOVAL);

  return 0;
}

// The FIFOs share the controller's FIFO RAM: the receive FIFO, then the IN endpoints' FIFOs
static int prv_fifo_init(const struct pbl_udc_dwc2 *d) {
  uint32_t depth = (d->quirks & DWC2_GD32) != 0U
                       ? GD32_FIFO_DEPTH
                       : PBL_FIELD_GET(GHWCFG3_DFIFODEPTH_MASK, prv_getreg(d, DWC2_GHWCFG3));
  uint32_t addr = d->rx_fifo;

  for (uint8_t n = 0U; n < d->udc.num_eps; n++) {
    addr += d->tx_fifo[n];
  }
  if (addr > depth) {
    return -ENOSPC;
  }

  addr = d->rx_fifo;
  prv_putreg(d, DWC2_GRXFSIZ, d->rx_fifo);
  for (uint8_t n = 0U; n < d->udc.num_eps; n++) {
    uint32_t value = ((uint32_t)d->tx_fifo[n] << 16) | addr;

    prv_putreg(d, n == 0U ? DWC2_DIEPTXF0 : DWC2_DIEPTXF(n), value);
    addr += d->tx_fifo[n];
  }

  prv_flush_tx(d, GRSTCTL_TXFNUM_ALL);
  prv_flush_rx(d);

  return 0;
}

// The core set up from its reset, disconnected
static int prv_start(const struct pbl_udc_dwc2 *d) {
  int ret;

  ret = prv_core_init(d);
  if (ret != 0) {
    return ret;
  }

  // The GD32 cores do not say whether they have DMA: through their FIFOs
  d->state->dma =
      PBL_FIELD_GET(GHWCFG2_OTGARCH_MASK, prv_getreg(d, DWC2_GHWCFG2)) == GHWCFG2_OTGARCH_DMA;
  if (d->state->dma) {
    prv_modify(d, DWC2_GAHBCFG, GAHBCFG_HBSTLEN_MASK,
               PBL_FIELD_PREP(GAHBCFG_HBSTLEN_MASK, GAHBCFG_HBSTLEN_INCR4) | GAHBCFG_DMAEN);
  }

  // Disconnected until the stack connects, at the speed the PHY allows
  prv_putreg(d, DWC2_PCGCCTL, 0U);
  prv_modify(d, DWC2_DCTL, 0U, DCTL_SDIS);
  prv_modify(d, DWC2_DCFG, DCFG_DSPD_MASK,
             PBL_FIELD_PREP(DCFG_DSPD_MASK, d->phy != nullptr ? DCFG_DSPD_HS : DCFG_DSPD_FS));

  ret = prv_fifo_init(d);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(d, DWC2_DIEPMSK, 0U);
  prv_putreg(d, DWC2_DOEPMSK, 0U);
  prv_putreg(d, DWC2_DAINTMSK, 0U);
  for (uint8_t n = 0U; n < d->udc.num_eps; n++) {
    prv_putreg(d, DWC2_DIEPCTL(n), (n == 0U) ? 0U : DEPCTL_SNAK);
    prv_putreg(d, DWC2_DOEPCTL(n), (n == 0U) ? 0U : DEPCTL_SNAK);
    prv_putreg(d, DWC2_DIEPINT(n), UINT32_MAX);
    prv_putreg(d, DWC2_DOEPINT(n), UINT32_MAX);
  }

  prv_putreg(d, DWC2_GINTSTS, UINT32_MAX);
  prv_putreg(d, DWC2_GINTMSK,
             GINT_USBRST | GINT_RESETDET | GINT_ENUMDNE | GINT_USBSUSP | GINT_WKUINT | GINT_IEPINT |
                 GINT_OEPINT | (d->state->dma ? 0U : GINT_RXFLVL));
  prv_modify(d, DWC2_GAHBCFG, 0U, GAHBCFG_GINTMSK);

  d->state->powered = true;
  pbl_irq_enable(d->irq);

  return 0;
}

static void prv_clocks_off(const struct pbl_udc_dwc2 *d) {
  (void)pbl_phy_power_off(d->phy);
  (void)pbl_clk_disable(&d->clk);
}

// The clock and the PHY on, then the core set up
static int prv_power_up(const struct pbl_udc_dwc2 *d) {
  int ret;

  ret = pbl_clk_enable(&d->clk);
  if (ret != 0) {
    return ret;
  }

  // The PLL the PHY of the GD32 runs on only locks with the transceiver powered
  if (prv_phy_type(d) == PHY_GD32_HS) {
    prv_gd32_phy_select(d);
  }

  ret = pbl_phy_power_on(d->phy);
  if (ret != 0) {
    if (prv_phy_type(d) == PHY_GD32_HS) {
      prv_modify(d, DWC2_GGPIO, STM32_GCCFG_PWRDWN, 0U);
    }
    (void)pbl_clk_disable(&d->clk);
    return ret;
  }

  ret = prv_start(d);
  if (ret != 0) {
    prv_clocks_off(d);
  }

  return ret;
}

// The transfers ended, then the PHY and the clocks off, the core with them
static void prv_power_down(const struct pbl_udc_dwc2 *d) {
  struct pbl_udc_dwc2_state *st = d->state;

  pbl_irq_lock();
  pbl_irq_disable(d->irq);
  st->powered = false;
  st->suspended = false;
  st->enumerated = false;
  st->gated = false;
  st->ep0_sink = false;
  for (uint8_t n = 0U; n < d->udc.num_eps; n++) {
    if (st->in[n].busy) {
      prv_done(d, n | PBL_UDC_EP_IN, &st->in[n], -ECONNRESET);
    }
    if (st->out[n].busy) {
      prv_done(d, n, &st->out[n], -ECONNRESET);
    }
  }
  pbl_irq_unlock();

  prv_clocks_off(d);
}

// From thread context: the core follows VBUS, up before the stack hears VBUS came, down after it
// heard VBUS went and disconnected
static void prv_vbus_changed(const struct pbl_phy *phy, struct pbl_phy_listener *listener) {
  struct pbl_udc_dwc2_state *st =
      PBL_CONTAINER_OF(listener, struct pbl_udc_dwc2_state, phy_listener);
  const struct pbl_udc_dwc2 *d = st->dwc2;
  bool vbus = false;
  int ret;

  pbl_mutex_lock(&st->vbus_lock, PBL_FOREVER);
  (void)pbl_phy_vbus_present(phy, &vbus);
  if (vbus && !st->powered) {
    ret = prv_power_up(d);
    if (ret == 0) {
      pbl_udc_vbus_changed(&d->udc, true);
    } else {
      PBL_LOG_ERR("power-up failed: %d", ret);
    }
  } else if (!vbus && st->powered) {
    // The stack disconnects through the core, which a suspended bus left gated
    pbl_irq_lock();
    prv_ungate(d, false);
    pbl_irq_unlock();
    pbl_udc_vbus_changed(&d->udc, false);
    prv_power_down(d);
  }
  pbl_mutex_unlock(&st->vbus_lock);
}

static int prv_init(const struct pbl_udc *udc) {
  const struct pbl_udc_dwc2 *d = prv_dwc2(udc);
  bool vbus;
  int ret;

  if (udc->num_eps > MAX_EPS) {
    return -EINVAL;
  }

  ret = pbl_regulator_enable(d->supply);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(d->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  if (pbl_phy_vbus_present(d->phy, &vbus) != 0) {
    return prv_power_up(d);
  }

  // A PHY that senses VBUS: the core is up while VBUS is present. Power counts as absent before
  // the listener may run, so that what it reports is the last word
  pbl_udc_vbus_changed(udc, false);
  d->state->dwc2 = d;
  d->state->phy_listener.vbus_changed = prv_vbus_changed;
  pbl_phy_add_listener(d->phy, &d->state->phy_listener);
  prv_vbus_changed(d->phy, &d->state->phy_listener);

  return 0;
}

// Resume signalling, once the bus has been idle long enough, then the bus is active again
static int prv_wakeup(const struct pbl_udc *udc) {
  const struct pbl_udc_dwc2 *d = prv_dwc2(udc);
  struct pbl_udc_dwc2_state *st = d->state;
  uint64_t since;

  pbl_irq_lock();
  if (!st->powered) {
    pbl_irq_unlock();
    return -ENOTCONN;
  }
  if (!st->suspended) {
    pbl_irq_unlock();
    return -EALREADY;
  }
  since = pbl_uptime_ms() - st->suspend_ms;
  pbl_irq_unlock();

  if (since < WAKEUP_IDLE_MS) {
    pbl_sleep_ms((uint32_t)(WAKEUP_IDLE_MS - since));
  }

  // The core may lose power meanwhile
  pbl_irq_lock();
  if (st->powered) {
    prv_ungate(d, true);
    prv_modify(d, DWC2_DCTL, 0U, DCTL_RWUSIG);
  }
  pbl_irq_unlock();
  pbl_sleep_ms(WAKEUP_RESUME_MS);

  pbl_irq_lock();
  if (!st->powered) {
    pbl_irq_unlock();
    return -ENOTCONN;
  }
  prv_modify(d, DWC2_DCTL, DCTL_RWUSIG, 0U);
  if (st->suspended) {
    st->suspended = false;
    pbl_udc_event(&d->udc, PBL_UDC_EVENT_RESUME, nullptr);
  }
  pbl_irq_unlock();

  return 0;
}

static const struct pbl_udc_ops s_ops = {
  .init = prv_init,
  .enable = prv_enable,
  .disable = prv_disable,
  .speed = prv_speed,
  .set_address = prv_set_address,
  .ep_enable = prv_ep_enable,
  .ep_disable = prv_ep_disable,
  .ep_set_halt = prv_ep_set_halt,
  .ep_queue = prv_ep_queue,
  .wakeup = prv_wakeup,
};

#define PBL_UDC_DWC2_DEFINE(sym, _name, _base, _irq, _quirks, _clk, _phy, _supply, _pinctrl,       \
                            _rx_fifo, _tx0_fifo, ...)                                              \
  PBL_UDC_STATE_DEFINE(sym);                                                                       \
  static struct pbl_udc_dwc2_state sym##_dwc2_state = {.vbus_lock = PBL_MUTEX_INITIALIZER};        \
  static const struct pbl_pinctrl sym##_dwc2_pins = PBL_PINCTRL(_pinctrl, nullptr, 0);             \
  PBL_DEVICE_INSTANCE(sym, struct pbl_udc_dwc2, struct pbl_udc, udc) = {                           \
    .udc = PBL_UDC_INIT(sym, _name, nullptr, &s_ops,                                               \
                        1U + PBL_ARRAY_SIZE(((const uint16_t[]){__VA_ARGS__})),                    \
                        (_phy) != nullptr ? PBL_UDC_SPEED_HIGH : PBL_UDC_SPEED_FULL, 0U, nullptr), \
    .base = (_base),                                                                               \
    .irq = (_irq),                                                                                 \
    .quirks = (_quirks),                                                                           \
    .clk = _clk,                                                                                   \
    .phy = (_phy),                                                                                 \
    .supply = (_supply),                                                                           \
    .pinctrl = &sym##_dwc2_pins,                                                                   \
    .rx_fifo = (_rx_fifo),                                                                         \
    .tx_fifo = {_tx0_fifo, __VA_ARGS__},                                                           \
    .state = &sym##_dwc2_state,                                                                    \
  };                                                                                               \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_UDC_DWC2_IRQ_PRIO, prv_isr, &sym##_inst, 0)

#include PBL_DT_INSTANCES(dwc2)
