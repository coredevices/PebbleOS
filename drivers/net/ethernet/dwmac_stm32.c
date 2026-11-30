/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "dwmac.h"

#include <pbl/devicetree.h>
#include <pbl/drivers/clk.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/mmio.h>
#include <pbl/soc/st/idle.h>
#include <pbl/util/bits.h>

#define SYSCFG_PMCR_EPIS_MASK PBL_GENMASK(23, 21)
#define SYSCFG_PMCR_EPIS_RMII (4U << 21)

struct pbl_eth_dwmac_stm32 {
  // SYSCFG register base.
  uintptr_t syscfg;
  // Offset of the SYSCFG register selecting the interface to the PHY.
  uint32_t syscfg_offset;
  // SYSCFG clock.
  struct pbl_clk syscfg_clk;
};

static int prv_init(const struct pbl_eth_dwmac *e) {
  const struct pbl_eth_dwmac_stm32 *st = e->glue_data;
  uint32_t epis = e->interface == DWMAC_RMII ? SYSCFG_PMCR_EPIS_RMII : 0U;
  int ret;

  if (st->syscfg_clk.ctrl != nullptr) {
    ret = pbl_device_init(&st->syscfg_clk.ctrl->dev);
    if (ret != 0) {
      return ret;
    }
  }

  ret = pbl_clk_enable(&st->syscfg_clk);
  if (ret != 0) {
    return ret;
  }

  pbl_modifyl(SYSCFG_PMCR_EPIS_MASK, epis, st->syscfg + st->syscfg_offset);
  // The selection must land before the MAC reset latches it
  (void)pbl_readl(st->syscfg + st->syscfg_offset);

  return 0;
}

// Receiving needs the MAC clocks, which stop in Stop mode
static void prv_start(const struct pbl_eth_dwmac *e) {
  (void)e;
  pbl_idle_state_block(SOC_STM32_IDLE_STOP);
}

static void prv_stop(const struct pbl_eth_dwmac *e) {
  (void)e;
  pbl_idle_state_release(SOC_STM32_IDLE_STOP);
}

static const struct pbl_eth_dwmac_glue_ops s_glue_ops = {
  .init = prv_init,
  .start = prv_start,
  .stop = prv_stop,
};

#define PBL_ETH_DWMAC_STM32_DEFINE(sym, _name, _base, _irq, _clk_mac, _clk_tx, _clk_rx, _syscfg, \
                                   _syscfg_offset, _syscfg_clk, _interface, _pbl, _no_pbl_x8,    \
                                   _phy, _pinctrl)                                               \
  static const struct pbl_eth_dwmac_stm32 sym##_stm32 = {                                        \
    .syscfg = (_syscfg),                                                                         \
    .syscfg_offset = (_syscfg_offset),                                                           \
    .syscfg_clk = _syscfg_clk,                                                                   \
  };                                                                                             \
  PBL_ETH_DWMAC_DEFINE(sym, _name, _base, _irq, _interface, _pbl, _no_pbl_x8, _phy, _pinctrl,    \
                       &s_glue_ops, &sym##_stm32, .clk_mac = _clk_mac, .clk_tx = _clk_tx,        \
                       .clk_rx = _clk_rx)

#include PBL_DT_INSTANCES(st_stm32_dwmac)
