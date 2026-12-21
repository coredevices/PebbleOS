/* SPDX-FileCopyrightText: 2025 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/devicetree/devices.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/rtc/driver.h>
#include <pbl/drivers/rtc/sf32lb.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/time.h>

#include <dt-bindings/clock/sifli,sf32lb57-pmuc.h>
#include <dt-bindings/clock/sifli,sf32lb58-pmuc.h>
#include <hardware/sf32lb52_rtc.h>

#ifdef CONFIG_SOC_SF32LB58
#include <hardware/sf32lb58_hpsys_cfg.h>

#define HPSYS_CFG(reg) SF32LB58_HPSYS_CFG_##reg##_OFFSET
#else
#include <hardware/sf32lb52_hpsys_cfg.h>

#define HPSYS_CFG(reg) SF32LB52_HPSYS_CFG_##reg##_OFFSET
#endif

// The 1 Hz calendar clock is clk_rtc / (DIVA_INT + DIVA_FRAC / 2^14) / DIVB.
#define DIVB           256U
#define DIVA_FRAC_BITS 14U

#define TIMEOUT_US 1000000U

// The clock notifier has no context, and the SoC has one RTC
static const struct pbl_rtc_sf32lb *s_rtc;

static const struct pbl_rtc_sf32lb *prv_rtc(const struct pbl_rtc *rtc) {
  return PBL_CONTAINER_OF(rtc, const struct pbl_rtc_sf32lb, rtc);
}

static inline uint32_t prv_getreg(const struct pbl_rtc_sf32lb *rtc, uint32_t offset) {
  return pbl_readl(rtc->base + offset);
}

static inline void prv_putreg(const struct pbl_rtc_sf32lb *rtc, uint32_t offset, uint32_t value) {
  pbl_writel(value, rtc->base + offset);
}

static inline void prv_modreg(const struct pbl_rtc_sf32lb *rtc, uint32_t offset, uint32_t clear,
                              uint32_t set) {
  pbl_modifyl(clear, set, rtc->base + offset);
}

static void prv_rate_changed(struct pbl_clk_notifier *nb, uint64_t rate_mhz);

// The clock the RTC counts, which the RTC selects on the SF32LB52 and the PMUC on the SF32LB57 and
// SF32LB58
static struct pbl_clk_notifier s_clk_nb = {
#ifdef CONFIG_SOC_SF32LB57
  .clk = PBL_CLK(&pbl_clk_sf32lb57_pmuc, SF32LB57_PMUC_CLK_RTC),
#elif defined(CONFIG_SOC_SF32LB58)
  .clk = PBL_CLK(&pbl_clk_sf32lb58_pmuc, SF32LB58_PMUC_CLK_LP),
#else
  .clk = PBL_CLK(&pbl_clk_sf32lb52_rtc, 0),
#endif
  .fn = prv_rate_changed,
};

static uint8_t prv_bcd2bin(uint32_t tens, uint32_t units) {
  return (uint8_t)(tens * 10U + units);
}

static int prv_enter_init(const struct pbl_rtc_sf32lb *rtc) {
  prv_modreg(rtc, SF32LB52_RTC_ISR_OFFSET, 0U, RTC_ISR_INIT);

  return PBL_POLL_BUSY_US((prv_getreg(rtc, SF32LB52_RTC_ISR_OFFSET) & RTC_ISR_INITF) != 0U, 0U,
                          TIMEOUT_US);
}

// The prescaler can be written while the calendar runs.
static void prv_set_prescaler(const struct pbl_rtc_sf32lb *rtc, uint64_t rate_mhz) {
  uint64_t diva = (rate_mhz << DIVA_FRAC_BITS) / (1000U * DIVB);

  prv_putreg(rtc, SF32LB52_RTC_PSCLR_OFFSET,
             PBL_FIELD_PREP(RTC_PSCLR_DIVA_INT_MASK, diva >> DIVA_FRAC_BITS) |
                 PBL_FIELD_PREP(RTC_PSCLR_DIVA_FRAC_MASK, diva) |
                 PBL_FIELD_PREP(RTC_PSCLR_DIVB_MASK, DIVB));
}

static void prv_rate_changed(struct pbl_clk_notifier *nb, uint64_t rate_mhz) {
  prv_set_prescaler(s_rtc, rate_mhz);
}

// Leaves initialization mode and waits for the calendar shadow registers to catch up.
static int prv_exit_init(const struct pbl_rtc_sf32lb *rtc) {
  prv_modreg(rtc, SF32LB52_RTC_ISR_OFFSET, RTC_ISR_INIT, 0U);
  prv_modreg(rtc, SF32LB52_RTC_ISR_OFFSET, RTC_ISR_RSF | RTC_ISR_TSOVF, 0U);

  return PBL_POLL_BUSY_US((prv_getreg(rtc, SF32LB52_RTC_ISR_OFFSET) & RTC_ISR_RSF) != 0U, 0U,
                          TIMEOUT_US);
}

static int prv_get_time(const struct pbl_rtc *dev, time_t *t) {
  const struct pbl_rtc_sf32lb *rtc = prv_rtc(dev);
  uint32_t tr;
  uint32_t dr;
  int ret;

  // The shadow registers can lag the calendar by over a second, RSF set or not: clear RSF and
  // wait for the next update. RSF stays clear in initialization mode; the registers are read as
  // they are then.
  prv_modreg(rtc, SF32LB52_RTC_ISR_OFFSET, RTC_ISR_RSF, 0U);
  ret = PBL_POLL_BUSY_US(
      (prv_getreg(rtc, SF32LB52_RTC_ISR_OFFSET) & (RTC_ISR_RSF | RTC_ISR_INITF)) != 0U, 0U,
      TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  // The date reads with ERR set when it rolled over since the time was read.
  do {
    tr = pbl_readl(rtc->cfg + HPSYS_CFG(RTC_TR));
    dr = pbl_readl(rtc->cfg + HPSYS_CFG(RTC_DR));
  } while ((dr & RTC_DR_ERR) != 0U);

  struct pbl_tm tm = {
    .tm_sec = prv_bcd2bin(PBL_FIELD_GET(RTC_TR_ST_MASK, tr), PBL_FIELD_GET(RTC_TR_SU_MASK, tr)),
    .tm_min = prv_bcd2bin(PBL_FIELD_GET(RTC_TR_MNT_MASK, tr), PBL_FIELD_GET(RTC_TR_MNU_MASK, tr)),
    .tm_hour = prv_bcd2bin(PBL_FIELD_GET(RTC_TR_HT_MASK, tr), PBL_FIELD_GET(RTC_TR_HU_MASK, tr)),
    .tm_mday = prv_bcd2bin(PBL_FIELD_GET(RTC_DR_DT_MASK, dr), PBL_FIELD_GET(RTC_DR_DU_MASK, dr)),
    .tm_mon = prv_bcd2bin(PBL_FIELD_GET(RTC_DR_MT, dr), PBL_FIELD_GET(RTC_DR_MU_MASK, dr)) - 1,
    .tm_year =
        prv_bcd2bin(PBL_FIELD_GET(RTC_DR_YT_MASK, dr), PBL_FIELD_GET(RTC_DR_YU_MASK, dr)) + 100,
  };

  *t = pbl_mktime(&tm);

  return 0;
}

static void prv_get_range(const struct pbl_rtc *dev, time_t *min, time_t *max) {
  // The calendar holds years 2000 to 2099.
  *min = 946684800LL;  // 2000-01-01 00:00:00 UTC
  *max = 4102444799LL; // 2099-12-31 23:59:59 UTC
}

static int prv_set_time(const struct pbl_rtc *dev, time_t t) {
  const struct pbl_rtc_sf32lb *rtc = prv_rtc(dev);
  struct pbl_tm tm;
  uint32_t tr;
  uint32_t dr;
  int ret;

  pbl_gmtime_r(&t, &tm);

  tr = PBL_FIELD_PREP(RTC_TR_ST_MASK, tm.tm_sec / 10) |
       PBL_FIELD_PREP(RTC_TR_SU_MASK, tm.tm_sec % 10) |
       PBL_FIELD_PREP(RTC_TR_MNT_MASK, tm.tm_min / 10) |
       PBL_FIELD_PREP(RTC_TR_MNU_MASK, tm.tm_min % 10) |
       PBL_FIELD_PREP(RTC_TR_HT_MASK, tm.tm_hour / 10) |
       PBL_FIELD_PREP(RTC_TR_HU_MASK, tm.tm_hour % 10);
  dr = PBL_FIELD_PREP(RTC_DR_DT_MASK, tm.tm_mday / 10) |
       PBL_FIELD_PREP(RTC_DR_DU_MASK, tm.tm_mday % 10) |
       PBL_FIELD_PREP(RTC_DR_MT, (tm.tm_mon + 1) / 10) |
       PBL_FIELD_PREP(RTC_DR_MU_MASK, (tm.tm_mon + 1) % 10) |
       PBL_FIELD_PREP(RTC_DR_WD_MASK, (tm.tm_wday == 0) ? 7 : tm.tm_wday) |
       PBL_FIELD_PREP(RTC_DR_YT_MASK, (tm.tm_year % 100) / 10) |
       PBL_FIELD_PREP(RTC_DR_YU_MASK, tm.tm_year % 10) | RTC_DR_CB;

  ret = prv_enter_init(rtc);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(rtc, SF32LB52_RTC_TR_OFFSET, tr);
  prv_putreg(rtc, SF32LB52_RTC_DR_OFFSET, dr);

  return prv_exit_init(rtc);
}

int pbl_rtc_sf32lb_init(const struct pbl_device *dev) {
  const struct pbl_rtc_sf32lb *rtc = PBL_CONTAINER_OF(dev, const struct pbl_rtc_sf32lb, rtc.dev);
  uint64_t rate_mhz;
  int ret;

  ret = pbl_clk_init(&s_clk_nb.clk);
  if (ret != 0) {
    return ret;
  }

  ret = prv_enter_init(rtc);
  if (ret != 0) {
    return ret;
  }

  // 24-hour format, calibration output off.
  prv_modreg(rtc, SF32LB52_RTC_CR_OFFSET, RTC_CR_FMT | RTC_CR_OSEL_MASK | RTC_CR_POL, 0U);
  prv_modreg(rtc, SF32LB52_RTC_ISR_OFFSET, RTC_ISR_INIT, 0U);

  ret = pbl_clk_get_rate(&s_clk_nb.clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }
  prv_set_prescaler(rtc, rate_mhz);
  s_rtc = rtc;
  pbl_clk_notifier_register(&s_clk_nb);

  return prv_exit_init(rtc);
}

const struct pbl_rtc_ops pbl_rtc_sf32lb_ops = {
  .get_time = prv_get_time,
  .set_time = prv_set_time,
  .get_range = prv_get_range,
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_rtc_rtc)
#include PBL_DT_INSTANCES(sifli_sf32lb58_rtc_rtc)
