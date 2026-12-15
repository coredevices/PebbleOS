/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/memc/stm32_fmc.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/stm32_fmc.h>

#define BANK1_BASE 0x60000000U
#define CS_SIZE    0x04000000U
#define NUM_CS     4U

#define MWID_8  0U
#define MWID_16 1U

int pbl_memc_stm32_fmc_prepare(const struct pbl_memc_stm32_fmc *fmc, uint32_t *hz) {
  uint64_t rate_mhz;
  int ret;

  if (!fmc->state->prepared) {
    ret = pbl_clk_enable(&fmc->clk);
    if (ret != 0) {
      return ret;
    }

    ret = pbl_pinctrl_select_state(&fmc->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
    if (ret != 0) {
      return ret;
    }

    fmc->state->prepared = true;
  }

  ret = pbl_clk_get_rate(&fmc->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  *hz = (uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ);

  return 0;
}

static uint32_t prv_cycles(uint16_t ns, uint32_t hz) {
  return (uint32_t)PBL_DIV_ROUND_UP((uint64_t)ns * hz, 1000000000ULL);
}

static int prv_cs_init(const struct pbl_memc_stm32_fmc *fmc, const struct pbl_memc_stm32_fmc_cs *cs,
                       uint32_t hz) {
  uint32_t n = (cs->addr - BANK1_BASE) / CS_SIZE;
  uint32_t addset = prv_cycles(cs->addr_setup_ns, hz);
  uint32_t addhld = PBL_MAX(prv_cycles(cs->addr_hold_ns, hz), 1U);
  uint32_t datast = PBL_MAX(prv_cycles(cs->data_setup_ns, hz), 1U);
  uint32_t busturn = prv_cycles(cs->bus_turnaround_ns, hz);
  uint32_t mtyp;
  uint32_t bcr;

  if (cs->addr < BANK1_BASE || n >= NUM_CS || (cs->width != 8U && cs->width != 16U)) {
    return -EINVAL;
  }

  switch (cs->type) {
    case PBL_MEMC_STM32_FMC_CS_SRAM:
      mtyp = FMC_BCR_MTYP_SRAM;
      break;
    case PBL_MEMC_STM32_FMC_CS_PSRAM:
      mtyp = FMC_BCR_MTYP_PSRAM;
      break;
    case PBL_MEMC_STM32_FMC_CS_NOR:
      mtyp = FMC_BCR_MTYP_NOR;
      break;
    default:
      return -ENOTSUP;
  }

  if (addset > 15U || addhld > 15U || datast > 255U || busturn > 15U) {
    return -EINVAL;
  }

  bcr = FMC_BCR_MBKEN | PBL_FIELD_PREP(FMC_BCR_MTYP_MASK, mtyp) |
        PBL_FIELD_PREP(FMC_BCR_MWID_MASK, cs->width == 16U ? MWID_16 : MWID_8) | FMC_BCR_WREN;
  if (cs->mux) {
    bcr |= FMC_BCR_MUXEN;
  }
  if (mtyp == FMC_BCR_MTYP_NOR) {
    bcr |= FMC_BCR_FACCEN;
  }

  pbl_writel(0U, fmc->base + STM32_FMC_BCR_OFFSET(n));
  pbl_writel(
      PBL_FIELD_PREP(FMC_BTR_ADDSET_MASK, addset) | PBL_FIELD_PREP(FMC_BTR_ADDHLD_MASK, addhld) |
          PBL_FIELD_PREP(FMC_BTR_DATAST_MASK, datast) |
          PBL_FIELD_PREP(FMC_BTR_BUSTURN_MASK, busturn) | FMC_BTR_CLKDIV_MASK | FMC_BTR_DATLAT_MASK,
      fmc->base + STM32_FMC_BTR_OFFSET(n));
  pbl_writel(bcr, fmc->base + STM32_FMC_BCR_OFFSET(n));

  return 0;
}

int pbl_memc_stm32_fmc_init(const struct pbl_device *dev) {
  const struct pbl_memc_stm32_fmc *fmc =
      PBL_CONTAINER_OF(dev, const struct pbl_memc_stm32_fmc, memc.dev);
  uint32_t hz;
  int ret;

  // A controller with no chip select to set up is left to the SDRAM driver
  if (fmc->num_cs == 0U) {
    return 0;
  }

  ret = pbl_memc_stm32_fmc_prepare(fmc, &hz);
  if (ret != 0) {
    return ret;
  }

  for (uint8_t i = 0U; i < fmc->num_cs; i++) {
    ret = prv_cs_init(fmc, &fmc->cs[i], hz);
    if (ret != 0) {
      return ret;
    }
  }

  if (fmc->fmcen) {
    pbl_modifyl(0U, FMC_BCR1_FMCEN, fmc->base + STM32_FMC_BCR_OFFSET(0));
  }

  return 0;
}

#include PBL_DT_INSTANCES(st_stm32f429_fmc)
#include PBL_DT_INSTANCES(st_stm32h7_fmc_stm32_fmc)
