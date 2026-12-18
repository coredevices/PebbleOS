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

#if defined(CONFIG_DT_HAS_ST_STM32F429_FMC_ENABLED) || \
    defined(CONFIG_DT_HAS_ST_STM32H7_FMC_ENABLED) || defined(CONFIG_DT_HAS_ST_STM32L5_FMC_ENABLED)
#include <hardware/stm32_fmc.h>
#elif defined(CONFIG_DT_HAS_GD_GD32E507_EXMC_ENABLED)
#include <hardware/gd32_exmc.h>

#define STM32_FMC_BCR_OFFSET(b) GD32_EXMC_SNCTL_OFFSET(b)
#define STM32_FMC_BTR_OFFSET(b) GD32_EXMC_SNTCFG_OFFSET(b)

#define FMC_BCR_MBKEN      EXMC_SNCTL_NRBKEN
#define FMC_BCR_MUXEN      EXMC_SNCTL_NRMUX
#define FMC_BCR_MTYP_MASK  EXMC_SNCTL_NRTP_MASK
#define FMC_BCR_MTYP_SRAM  EXMC_SNCTL_NRTP_SRAM
#define FMC_BCR_MTYP_PSRAM EXMC_SNCTL_NRTP_PSRAM
#define FMC_BCR_MTYP_NOR   EXMC_SNCTL_NRTP_NOR
#define FMC_BCR_MWID_MASK  EXMC_SNCTL_NRW_MASK
#define FMC_BCR_FACCEN     EXMC_SNCTL_NREN
#define FMC_BCR_BURSTEN    EXMC_SNCTL_SBRSTEN
#define FMC_BCR_WAITPOL    EXMC_SNCTL_NRWTPOL
#define FMC_BCR_WAITCFG    EXMC_SNCTL_NRWTCFG
#define FMC_BCR_WREN       EXMC_SNCTL_WREN
#define FMC_BCR_WAITEN     EXMC_SNCTL_NRWTEN
#define FMC_BCR_CBURSTRW   EXMC_SNCTL_SYNCWR

// No global enable
#define FMC_BCR1_FMCEN     0U

#define FMC_BTR_ADDSET_MASK  EXMC_SNTCFG_ASET_MASK
#define FMC_BTR_ADDHLD_MASK  EXMC_SNTCFG_AHLD_MASK
#define FMC_BTR_DATAST_MASK  EXMC_SNTCFG_DSET_MASK
#define FMC_BTR_BUSTURN_MASK EXMC_SNTCFG_BUSLAT_MASK
#define FMC_BTR_CLKDIV_MASK  EXMC_SNTCFG_CKDIV_MASK
#define FMC_BTR_DATLAT_MASK  EXMC_SNTCFG_DLAT_MASK
#endif

#define BANK1_BASE 0x60000000U
#define CS_SIZE    0x04000000U
#define NUM_CS     4U

#define MWID_8  0U
#define MWID_16 1U

static int prv_prepare(const struct pbl_memc_stm32_fmc *fmc, uint32_t *hz) {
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

int pbl_memc_stm32_fmc_prepare(const struct pbl_memc_stm32_fmc *fmc, uint32_t *hz) {
  fmc->state->always_on = true;

  return prv_prepare(fmc, hz);
}

static uint32_t prv_cycles(uint16_t ns, uint32_t hz) {
  return (uint32_t)PBL_DIV_ROUND_UP((uint64_t)ns * hz, 1000000000ULL);
}

static bool prv_is_sync(const struct pbl_memc_stm32_fmc_cs *cs) {
  return cs->type == PBL_MEMC_STM32_FMC_CS_NOR_SYNC ||
         cs->type == PBL_MEMC_STM32_FMC_CS_NOR_SYNC_READ;
}

static uint32_t prv_clkdiv(const struct pbl_memc_stm32_fmc_cs *cs, uint32_t hz) {
  if (cs->clk_period_ns == 0U) {
    return 15U;
  }

  return PBL_CLAMP(prv_cycles(cs->clk_period_ns, hz), 2U, 16U) - 1U;
}

// In clock cycles, at least the 2 of the shortest latency
static uint32_t prv_latency(const struct pbl_memc_stm32_fmc_cs *cs, uint32_t hz) {
  uint32_t cycles = PBL_DIV_ROUND_UP(prv_cycles(cs->data_latency_ns, hz), prv_clkdiv(cs, hz) + 1U);

  return PBL_CLAMP(cycles, 2U, 17U);
}

static const struct pbl_memc_stm32_fmc_cs *prv_cs(const struct pbl_memc_stm32_fmc *fmc,
                                                  uintptr_t addr) {
  for (uint8_t i = 0U; i < fmc->num_cs; i++) {
    if (fmc->cs[i].addr == addr) {
      return &fmc->cs[i];
    }
  }

  return nullptr;
}

static int prv_cs_set(const struct pbl_memc_stm32_fmc *fmc, const struct pbl_memc_stm32_fmc_cs *cs,
                      bool burst) {
  const uint32_t hz = fmc->state->hz;
  uint32_t n = (cs->addr - BANK1_BASE) / CS_SIZE;
  uint32_t addset = prv_cycles(cs->addr_setup_ns, hz);
  uint32_t addhld = PBL_MAX(prv_cycles(cs->addr_hold_ns, hz), 1U);
  uint32_t datast = PBL_MAX(prv_cycles(cs->data_setup_ns, hz), 1U);
  uint32_t busturn = prv_cycles(cs->bus_turnaround_ns, hz);
  uint32_t clkdiv = FMC_BTR_CLKDIV_MASK;
  uint32_t datlat = FMC_BTR_DATLAT_MASK;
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
    case PBL_MEMC_STM32_FMC_CS_NOR_SYNC:
    case PBL_MEMC_STM32_FMC_CS_NOR_SYNC_READ:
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

  if (burst) {
    bcr |= FMC_BCR_BURSTEN;
    if (cs->type == PBL_MEMC_STM32_FMC_CS_NOR_SYNC) {
      bcr |= FMC_BCR_CBURSTRW;
    }
    if (cs->wait) {
      bcr |= FMC_BCR_WAITEN;
    }
    if (cs->wait_high) {
      bcr |= FMC_BCR_WAITPOL;
    }
    if (cs->wait_during) {
      bcr |= FMC_BCR_WAITCFG;
    }

    clkdiv = PBL_FIELD_PREP(FMC_BTR_CLKDIV_MASK, prv_clkdiv(cs, hz));
    datlat = PBL_FIELD_PREP(FMC_BTR_DATLAT_MASK, prv_latency(cs, hz) - 2U);
  }

  pbl_writel(0U, fmc->base + STM32_FMC_BCR_OFFSET(n));
  pbl_writel(PBL_FIELD_PREP(FMC_BTR_ADDSET_MASK, addset) |
                 PBL_FIELD_PREP(FMC_BTR_ADDHLD_MASK, addhld) |
                 PBL_FIELD_PREP(FMC_BTR_DATAST_MASK, datast) |
                 PBL_FIELD_PREP(FMC_BTR_BUSTURN_MASK, busturn) | clkdiv | datlat,
             fmc->base + STM32_FMC_BTR_OFFSET(n));
  pbl_writel(bcr, fmc->base + STM32_FMC_BCR_OFFSET(n));

  return 0;
}

static const struct pbl_memc_stm32_fmc *prv_fmc(const struct pbl_memc *memc) {
  return PBL_CONTAINER_OF(memc, const struct pbl_memc_stm32_fmc, memc);
}

static int prv_get_burst(const struct pbl_memc *memc, uintptr_t addr,
                         struct pbl_memc_burst *burst) {
  const struct pbl_memc_stm32_fmc *fmc = prv_fmc(memc);
  const struct pbl_memc_stm32_fmc_cs *cs = prv_cs(fmc, addr);
  const uint32_t hz = fmc->state->hz;

  if (cs == nullptr || !prv_is_sync(cs)) {
    return -ENOTSUP;
  }

  burst->hz = hz / (prv_clkdiv(cs, hz) + 1U);
  burst->latency = (uint8_t)prv_latency(cs, hz);

  return 0;
}

static int prv_set_burst(const struct pbl_memc *memc, uintptr_t addr, bool enable) {
  const struct pbl_memc_stm32_fmc *fmc = prv_fmc(memc);
  const struct pbl_memc_stm32_fmc_cs *cs = prv_cs(fmc, addr);

  if (cs == nullptr || !prv_is_sync(cs)) {
    return -ENOTSUP;
  }

  return prv_cs_set(fmc, cs, enable);
}

// The pins go to their sleep state once every memory on a chip select is powered down
static int prv_pm_suspend(const struct pbl_memc *memc) {
  const struct pbl_memc_stm32_fmc *fmc = prv_fmc(memc);
  struct pbl_memc_stm32_fmc_state *st = fmc->state;
  int ret;

  if (st->always_on || st->asleep >= fmc->num_cs) {
    return -ENOTSUP;
  }

  if (st->asleep + 1U == fmc->num_cs) {
    ret = pbl_pinctrl_select_state(&fmc->pinctrl, PBL_PINCTRL_STATE_SLEEP);
    if (ret != 0) {
      return ret;
    }
  }

  st->asleep++;

  return 0;
}

static void prv_pm_resume(const struct pbl_memc *memc) {
  const struct pbl_memc_stm32_fmc *fmc = prv_fmc(memc);
  struct pbl_memc_stm32_fmc_state *st = fmc->state;

  if (st->asleep == fmc->num_cs) {
    (void)pbl_pinctrl_select_state(&fmc->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  }

  st->asleep--;
}

const struct pbl_memc_ops pbl_memc_stm32_fmc_ops = {
  .get_burst = prv_get_burst,
  .set_burst = prv_set_burst,
  .pm_suspend = prv_pm_suspend,
  .pm_resume = prv_pm_resume,
};

int pbl_memc_stm32_fmc_init(const struct pbl_device *dev) {
  const struct pbl_memc_stm32_fmc *fmc =
      PBL_CONTAINER_OF(dev, const struct pbl_memc_stm32_fmc, memc.dev);
  int ret;

  // A controller with no chip select to set up is left to the SDRAM driver
  if (fmc->num_cs == 0U) {
    return 0;
  }

  ret = prv_prepare(fmc, &fmc->state->hz);
  if (ret != 0) {
    return ret;
  }

  for (uint8_t i = 0U; i < fmc->num_cs; i++) {
    ret = prv_cs_set(fmc, &fmc->cs[i], false);
    if (ret != 0) {
      return ret;
    }
  }

  if (fmc->fmcen) {
    pbl_modifyl(0U, FMC_BCR1_FMCEN, fmc->base + STM32_FMC_BCR_OFFSET(0));
  }

  return 0;
}

#include PBL_DT_INSTANCES(gd_gd32e507_exmc)
#include PBL_DT_INSTANCES(st_stm32f429_fmc)
#include PBL_DT_INSTANCES(st_stm32h7_fmc_stm32_fmc)
#include PBL_DT_INSTANCES(st_stm32l5_fmc)
