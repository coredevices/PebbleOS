/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/cal.h>
#include <pbl/drivers/clk/sf32lb57_pmuc.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/soc/sifli/idle.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/sf32lb57_hpsys_rcc.h>
#include <hardware/sf32lb57_pmuc.h>

PBL_LOG_MODULE_DECLARE(driver_clk, CONFIG_DRIVER_CLK_LOG_LEVEL);

// Nominal, until the first gate
#define LRC10_HZ 10000U
#define LRC32_HZ 32000U
#define HRC48_HZ 48000000U
// At about 32 kHz, it starts within a few periods
#define LRC32_READY_US 1000U
// The crystal takes some hundred milliseconds to start; the limit and the bias are the vendor's
#define LXT32_READY_US 1000000U
#define LXT32_BM       2U
#define LXT32_AMP_BM   3U

// The RC10CAL counter of the HPSYS RCC counts 48 MHz crystal cycles over a number of LRC10 cycles
#define REF_HZ          48000000.0f
#define GATE_CYCLES     CONFIG_CLK_SF32LB57_PMUC_LRC10_CAL_GATE_CYCLES
#define PERIOD_MS       (CONFIG_CLK_SF32LB57_PMUC_LRC10_CAL_PERIOD_S * 1000U)
#define DONE_TIMEOUT_US 2000U
// Below the slowest LRC10 seen, so that a gate is given all the time it may take
#define LRC10_MIN_HZ 8000U

// The SF32LB52 LRC10 model; see the RC10K page of the clock driver documentation.
static const struct pbl_freq_track_params s_params = {
  .wfm = 7.2e-6f,
  .wander = 8e-6f,
  .rw = 1.1e-6f,
  .reject_sigma = 5.0f,
  .max_rejects = 3U,
};

static const struct pbl_clk_cal_ops s_cal_ops;

PBL_CLK_CAL_DEFINE(s_cal, &s_cal_ops, &s_params, PBL_CLK(SF32LB57_PMUC, SF32LB57_CLK_LRC10),
                   GATE_CYCLES, PERIOD_MS);

static uintptr_t s_rcc;
static uint64_t s_gate_start_ms;

static const struct pbl_clk_sf32lb57_pmuc *prv_pmuc(const struct pbl_clk_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_clk_sf32lb57_pmuc, ctrl);
}

static inline uint32_t prv_cal_result(void) {
  return pbl_readl(s_rcc + SF32LB57_HPSYS_RCC_RC10CAL2_OFFSET);
}

static int prv_cal_start(const struct pbl_clk_cal *cal, uint32_t cycles) {
  uint32_t ctrl;
  int ret;

  if (cycles == 0U || cycles > PBL_FIELD_GET(HPSYS_RCC_RC10CAL1_CAL_LENGTH_MASK, UINT32_MAX)) {
    return -EINVAL;
  }

  // The crystal must keep counting through the gate
  pbl_idle_state_block(SOC_SF32LB_IDLE_DEEPWFI);

  // One gate, on LRC10 (CAL_SEL clear)
  ctrl = PBL_FIELD_PREP(HPSYS_RCC_RC10CAL1_CAL_LENGTH_MASK, cycles) |
         PBL_FIELD_PREP(HPSYS_RCC_RC10CAL1_CON_NUM_MASK, 1U) | HPSYS_RCC_RC10CAL1_CON_MODE;
  pbl_writel(ctrl, s_rcc + SF32LB57_HPSYS_RCC_RC10CAL1_OFFSET);
  pbl_writel(ctrl | HPSYS_RCC_RC10CAL1_CAL_START, s_rcc + SF32LB57_HPSYS_RCC_RC10CAL1_OFFSET);
  s_gate_start_ms = pbl_uptime_ms();

  // DONE stays set from the previous gate until this one starts
  ret =
      PBL_POLL_BUSY_US((prv_cal_result() & HPSYS_RCC_RC10CAL2_CAL_DONE) == 0U, 0U, DONE_TIMEOUT_US);
  if (ret != 0) {
    pbl_idle_state_release(SOC_SF32LB_IDLE_DEEPWFI);
  }

  return ret;
}

static int prv_cal_finish(const struct pbl_clk_cal *cal, uint32_t cycles, float *hz) {
  const uint32_t result = prv_cal_result();
  uint32_t count;

  if ((result & HPSYS_RCC_RC10CAL2_CAL_DONE) == 0U) {
    if (pbl_uptime_ms() - s_gate_start_ms <= (uint64_t)cycles * 1000U / LRC10_MIN_HZ) {
      return -EINPROGRESS;
    }
    pbl_idle_state_release(SOC_SF32LB_IDLE_DEEPWFI);
    return -ETIMEDOUT;
  }

  count = PBL_FIELD_GET(HPSYS_RCC_RC10CAL2_CAL_RSLT_MASK, result);
  pbl_idle_state_release(SOC_SF32LB_IDLE_DEEPWFI);

  if (count == 0U) {
    return -EIO;
  }

  *hz = REF_HZ * (float)cycles / (float)count;

  return 0;
}

static const struct pbl_clk_cal_ops s_cal_ops = {
  .start = prv_cal_start,
  .finish = prv_cal_finish,
};

static uint32_t prv_read(const struct pbl_clk_controller *ctrl, uint32_t offset) {
  return pbl_readl(prv_pmuc(ctrl)->base + offset);
}

static int prv_get_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t parent_mhz,
                        uint64_t *rate_mhz) {
  switch (id) {
    case SF32LB57_CLK_LRC10:
      *rate_mhz = pbl_clk_cal_get_rate(&s_cal);
      if (*rate_mhz == 0U) {
        // Not calibrated
        *rate_mhz = LRC10_HZ * 1000ULL;
      }
      return 0;
    case SF32LB57_CLK_LRC32:
      *rate_mhz = LRC32_HZ * 1000ULL;
      return 0;
    case SF32LB57_CLK_HRC48:
      *rate_mhz = HRC48_HZ * 1000ULL;
      return 0;
    case SF32LB57_CLK_LXT32:
    case SF32LB57_CLK_HXT48:
    case SF32LB57_CLK_HXT48_DLL:
    case SF32LB57_CLK_WDT:
    case SF32LB57_CLK_RTC:
      if (parent_mhz == 0U) {
        return -ENODEV;
      }
      *rate_mhz = parent_mhz;
      return 0;
    default:
      return -EINVAL;
  }
}

static int prv_get_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          struct pbl_clk *parent) {
  const struct pbl_clk_sf32lb57_pmuc *pmuc = prv_pmuc(ctrl);
  uint32_t cr;

  switch (id) {
    case SF32LB57_CLK_LXT32:
      if (!pbl_clk_is_connected(&pmuc->lxt32)) {
        return -ENOENT;
      }
      *parent = pmuc->lxt32;
      return 0;
    case SF32LB57_CLK_HXT48:
      *parent = pmuc->hxt48;
      return 0;
    case SF32LB57_CLK_HXT48_DLL:
      *parent = (struct pbl_clk)PBL_CLK(ctrl, SF32LB57_CLK_HXT48);
      return 0;
    case SF32LB57_CLK_WDT:
      cr = prv_read(ctrl, SF32LB57_PMUC_CR_OFFSET);
      *parent = (struct pbl_clk)PBL_CLK(
          ctrl, (cr & PMUC_CR_SEL_WDT) != 0U ? SF32LB57_CLK_LRC32 : SF32LB57_CLK_LRC10);
      return 0;
    case SF32LB57_CLK_RTC:
      cr = prv_read(ctrl, SF32LB57_PMUC_CR_OFFSET);
      *parent = (struct pbl_clk)PBL_CLK(
          ctrl, (cr & PMUC_CR_SEL_RTC) != 0U ? SF32LB57_CLK_LXT32 : SF32LB57_CLK_LRC10);
      return 0;
    default:
      return -ENOENT;
  }
}

static int prv_lxt32_enable(uintptr_t base) {
  const uintptr_t reg = base + SF32LB57_PMUC_LXT_CR_OFFSET;

  // It keeps running across resets
  if ((pbl_readl(reg) & PMUC_LXT_CR_RDY) != 0U) {
    return 0;
  }

  pbl_modifyl(PMUC_LXT_CR_EN | PMUC_LXT_CR_RSN, 0U, reg);
  pbl_modifyl(PMUC_LXT_CR_BM_MASK | PMUC_LXT_CR_AMP_BM_MASK | PMUC_LXT_CR_CAP_SEL,
              PBL_FIELD_PREP(PMUC_LXT_CR_BM_MASK, LXT32_BM) |
                  PBL_FIELD_PREP(PMUC_LXT_CR_AMP_BM_MASK, LXT32_AMP_BM) | PMUC_LXT_CR_EN |
                  PMUC_LXT_CR_RSN,
              reg);

  return PBL_POLL_BUSY_US((pbl_readl(reg) & PMUC_LXT_CR_RDY) != 0U, 10U, LXT32_READY_US);
}

static int prv_enable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const uintptr_t base = prv_pmuc(ctrl)->base;

  switch (id) {
    case SF32LB57_CLK_HXT48_DLL:
      pbl_modifyl(0U, PMUC_HXT_CR1_BUF_DLL_EN, base + SF32LB57_PMUC_HXT_CR1_OFFSET);
      return 0;
    case SF32LB57_CLK_LRC32:
      pbl_modifyl(0U, PMUC_LRC32_CR_EN, base + SF32LB57_PMUC_LRC32_CR_OFFSET);
      return PBL_POLL_BUSY_US(
          (pbl_readl(base + SF32LB57_PMUC_LRC32_CR_OFFSET) & PMUC_LRC32_CR_RDY) != 0U, 10U,
          LRC32_READY_US);
    case SF32LB57_CLK_LXT32:
      return prv_lxt32_enable(base);
    default:
      return 0;
  }
}

static int prv_disable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const uintptr_t base = prv_pmuc(ctrl)->base;

  switch (id) {
    case SF32LB57_CLK_HXT48_DLL:
      pbl_modifyl(PMUC_HXT_CR1_BUF_DLL_EN, 0U, base + SF32LB57_PMUC_HXT_CR1_OFFSET);
      return 0;
    case SF32LB57_CLK_LRC32:
      pbl_modifyl(PMUC_LRC32_CR_EN, 0U, base + SF32LB57_PMUC_LRC32_CR_OFFSET);
      return 0;
    case SF32LB57_CLK_LXT32:
      pbl_modifyl(PMUC_LXT_CR_EN | PMUC_LXT_CR_RSN, 0U, base + SF32LB57_PMUC_LXT_CR_OFFSET);
      return 0;
    default:
      return 0;
  }
}

static int prv_set_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          const struct pbl_clk *parent) {
  uint32_t mask;
  uint32_t sel;

  if (parent->ctrl != ctrl) {
    return -EINVAL;
  }

  switch (id) {
    case SF32LB57_CLK_WDT:
      mask = PMUC_CR_SEL_WDT;
      if (parent->id == SF32LB57_CLK_LRC10) {
        sel = 0U;
      } else if (parent->id == SF32LB57_CLK_LRC32) {
        sel = mask;
      } else {
        return -EINVAL;
      }
      break;
    case SF32LB57_CLK_RTC:
      mask = PMUC_CR_SEL_RTC;
      if (parent->id == SF32LB57_CLK_LRC10) {
        sel = 0U;
      } else if (parent->id == SF32LB57_CLK_LXT32) {
        sel = mask;
      } else {
        return -EINVAL;
      }
      break;
    default:
      return -EINVAL;
  }

  pbl_modifyl(mask, sel, prv_pmuc(ctrl)->base + SF32LB57_PMUC_CR_OFFSET);

  return 0;
}

int pbl_clk_sf32lb57_pmuc_init(const struct pbl_device *dev) {
  const struct pbl_clk_sf32lb57_pmuc *pmuc =
      PBL_CONTAINER_OF(dev, const struct pbl_clk_sf32lb57_pmuc, ctrl.dev);
  const struct pbl_clk rtc = PBL_CLK(&pmuc->ctrl, SF32LB57_CLK_RTC);
  const struct pbl_clk lrc10 = PBL_CLK(&pmuc->ctrl, SF32LB57_CLK_LRC10);
  struct pbl_clk parent;
  int ret;

  ret = pbl_pinctrl_select_state(&pmuc->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  // The unit itself runs from it
  ret = pbl_clk_enable(&(struct pbl_clk)PBL_CLK(&pmuc->ctrl, SF32LB57_CLK_WDT));
  if (ret != 0) {
    return ret;
  }

  // The selection outlives resets, and so may name a crystal that no longer runs
  ret = pbl_clk_enable(&rtc);
  if (ret != 0) {
    PBL_LOG_ERR("clk_rtc source not running (%d), using LRC10", ret);
    ret = pbl_clk_set_parent(&rtc, &lrc10);
    if (ret == 0) {
      ret = pbl_clk_enable(&rtc);
    }
    if (ret != 0) {
      return ret;
    }
  }

  // Enabled, clk_rtc has its new source started before it switches. Without the crystal, stay on
  // LRC10: the system still runs, at a higher current.
  ret = pbl_clk_assign(pmuc->assigned);
  if (ret == -ETIMEDOUT) {
    PBL_LOG_ERR("LXT32 did not start, using LRC10");
  } else if (ret != 0) {
    return ret;
  }

  // Each gate costs a wakeup of 200 ms, for nothing if only the watchdogs count LRC10
  ret = pbl_clk_get_parent(&rtc, &parent);
  if (ret != 0) {
    return ret;
  }
  if (pbl_clk_eq(&parent, &lrc10)) {
    s_rcc = pmuc->rcc;
    pbl_clk_cal_start(&s_cal, LRC10_HZ);
  }

  return 0;
}

const struct pbl_clk_controller_ops pbl_clk_sf32lb57_pmuc_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
  .get_rate = prv_get_rate,
  .get_parent = prv_get_parent,
  .set_parent = prv_set_parent,
};

#include PBL_DT_INSTANCES(sifli_sf32lb57_pmuc_clk)
