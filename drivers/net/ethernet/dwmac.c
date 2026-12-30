/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "dwmac.h"

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/net/ethernet.h>
#include <pbl/drivers/net/mdio.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>

int pbl_eth_dwmac__wait_clear(uintptr_t reg, uint32_t mask, uint32_t timeout_us) {
  for (uint32_t us = 0U; us < timeout_us; us++) {
    if ((pbl_readl(reg) & mask) == 0U) {
      return 0;
    }
    pbl_busy_wait_us(1U);
  }

  return (pbl_readl(reg) & mask) == 0U ? 0 : -ETIMEDOUT;
}

int pbl_eth_dwmac__enable_clocks(const struct pbl_eth_dwmac *e) {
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

// The top 6 bits of the bit-reversed CRC-32 of the address
uint32_t pbl_eth_dwmac__hash_bin(const uint8_t addr[PBL_ETH_ADDR_LEN]) {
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

// MDC within 2.5 MHz, as the MAC's own divider table sets it from the bus clock
static uint32_t prv_mdc_cr(uint64_t rate_hz) {
  if (rate_hz < 35000000U) {
    return DWMAC_MDC_CR_DIV16;
  }
  if (rate_hz < 60000000U) {
    return DWMAC_MDC_CR_DIV26;
  }
  if (rate_hz < 100000000U) {
    return DWMAC_MDC_CR_DIV42;
  }
  if (rate_hz < 150000000U) {
    return DWMAC_MDC_CR_DIV62;
  }
  if (rate_hz < 250000000U) {
    return DWMAC_MDC_CR_DIV102;
  }
  return DWMAC_MDC_CR_DIV124;
}

int pbl_mdio_dwmac__init(const struct pbl_mdio *mdio) {
  const struct pbl_mdio_dwmac *m = pbl_mdio_dwmac__from_mdio(mdio);
  uint64_t rate_mhz;
  int ret;

  ret = pbl_clk_enable(&m->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_get_rate(&m->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  m->state->cr = prv_mdc_cr(rate_mhz / 1000U);

  return pbl_pinctrl_select_state(&m->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
}

#include PBL_DT_INSTANCES(snps_dwmac_mdio)
