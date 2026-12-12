/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdbool.h>
#include <stdint.h>

#include <pbl/devicetree/regs.h>
#include <pbl/kernel/init.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/reboot.h>
#include <pbl/kernel/time.h>

#include <hardware/nrf52_approtect.h>
#include <hardware/nrf52_ficr.h>
#include <hardware/nrf52_nvmc.h>
#include <hardware/nrf52_uicr.h>

static void prv_uicr_write(uint32_t val, uintptr_t offset) {
  pbl_writel(NVMC_CONFIG_WEN_WEN, PBL_DT_REG_NVMC + NRF52_NVMC_CONFIG_OFFSET);
  pbl_writel(val, PBL_DT_REG_UICR + offset);
  while ((pbl_readl(PBL_DT_REG_NVMC + NRF52_NVMC_READY_OFFSET) & NVMC_READY_READY) == 0U) {
  }
  pbl_writel(NVMC_CONFIG_WEN_REN, PBL_DT_REG_NVMC + NRF52_NVMC_CONFIG_OFFSET);
}

//! First silicon revision of each part with the hardened APPROTECT.
static uint32_t prv_hardened_approtect_revision(uint32_t part) {
  switch (part) {
    case FICR_PART_NRF52832:
      return 0x07U;
    case FICR_PART_NRF52840:
      return 0x05U;
    default:
      return UINT32_MAX;
  }
}

static void prv_approtect_init(void) {
  uint32_t part = pbl_readl(PBL_DT_REG_FICR + NRF52_FICR_PART_OFFSET);

  if (pbl_readl(PBL_DT_REG_FICR + NRF52_FICR_REVISION_OFFSET) <
      prv_hardened_approtect_revision(part)) {
    return;
  }

  pbl_writel(pbl_readl(PBL_DT_REG_UICR + NRF52_UICR_APPROTECT_OFFSET),
             PBL_DT_REG_CLOCK + NRF52_APPROTECT_DISABLE_OFFSET);
}

static bool prv_reset_pin_connected(void) {
  for (unsigned int i = 0U; i < 2U; i++) {
    if ((pbl_readl(PBL_DT_REG_UICR + NRF52_UICR_PSELRESET_OFFSET(i)) &
         UICR_PSELRESET_DISCONNECTED) != 0U) {
      return false;
    }
  }

  return true;
}

static void prv_uicr_init(void) {
  uint32_t nfcpins = pbl_readl(PBL_DT_REG_UICR + NRF52_UICR_NFCPINS_OFFSET);
  if ((nfcpins & UICR_NFCPINS_PROTECT_NFC) != 0U) {
    prv_uicr_write(nfcpins & ~UICR_NFCPINS_PROTECT_NFC, NRF52_UICR_NFCPINS_OFFSET);
    pbl_reboot_emergency();
  }

  if (!prv_reset_pin_connected()) {
    prv_uicr_write(CONFIG_SOC_NRF52_RESET_PIN, NRF52_UICR_PSELRESET_OFFSET(0));
    prv_uicr_write(CONFIG_SOC_NRF52_RESET_PIN, NRF52_UICR_PSELRESET_OFFSET(1));
    pbl_reboot_emergency();
  }
}

void pbl_soc_early_init(void) {
  // The CPU runs at 64 MHz, from HFCLK
  pbl_cycles_per_sec_set(64000000U);

  prv_approtect_init();
  prv_uicr_init();

  pbl_writel(NVMC_ICACHECNF_CACHEEN, PBL_DT_REG_NVMC + NRF52_NVMC_ICACHECNF_OFFSET);
}
