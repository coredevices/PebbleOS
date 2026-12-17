/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdatomic.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/rtc/stm32.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/time.h>
#include <pbl/util/units.h>

#include <hardware/stm32_rtc.h>

#ifdef CONFIG_RTC_STM32_TIMER
// The sub-second counter counts the timer, 1024 Hz on a 32.768 kHz clock
#define PREDIV_A 31U
#else
// The asynchronous prescaler at its largest, for the least power
#define PREDIV_A 127U
#endif

#define INIT_TIMEOUT_US 100000U

// The alarm matches the day of the month, the same in each of the next 28 days at most
#define ALARM_MAX_S (28 * 24 * 60 * 60)

static const struct pbl_rtc_stm32 *prv_rtc(const struct pbl_rtc *rtc) {
  return PBL_CONTAINER_OF(rtc, const struct pbl_rtc_stm32, rtc);
}

static inline uint32_t prv_getreg(const struct pbl_rtc_stm32 *rtc, uint32_t offset) {
  return pbl_readl(rtc->base + offset);
}

static inline void prv_putreg(const struct pbl_rtc_stm32 *rtc, uint32_t offset, uint32_t value) {
  pbl_writel(value, rtc->base + offset);
}

static uint8_t prv_bcd(uint32_t tens, uint32_t units) {
  return (uint8_t)(tens * 10U + units);
}

// Seconds since the epoch of a time and date register
static time_t prv_tr_dr_secs(uint32_t tr, uint32_t dr) {
  struct pbl_tm tm = {
    .tm_sec = prv_bcd(PBL_FIELD_GET(RTC_TR_ST_MASK, tr), PBL_FIELD_GET(RTC_TR_SU_MASK, tr)),
    .tm_min = prv_bcd(PBL_FIELD_GET(RTC_TR_MNT_MASK, tr), PBL_FIELD_GET(RTC_TR_MNU_MASK, tr)),
    .tm_hour = prv_bcd(PBL_FIELD_GET(RTC_TR_HT_MASK, tr), PBL_FIELD_GET(RTC_TR_HU_MASK, tr)),
    .tm_mday = prv_bcd(PBL_FIELD_GET(RTC_DR_DT_MASK, dr), PBL_FIELD_GET(RTC_DR_DU_MASK, dr)),
    .tm_mon = prv_bcd(PBL_FIELD_GET(RTC_DR_MT, dr), PBL_FIELD_GET(RTC_DR_MU_MASK, dr)) - 1,
    .tm_year = prv_bcd(PBL_FIELD_GET(RTC_DR_YT_MASK, dr), PBL_FIELD_GET(RTC_DR_YU_MASK, dr)) + 100,
  };

  return pbl_mktime(&tm);
}

// The registers take writes in the backup domain, which the clock controller unlocked for the
// LSE, once their own protection is lifted. The alarm interrupt, which locks them again when it is
// done, stays masked until then.
static void prv_unlock(const struct pbl_rtc_stm32 *rtc) {
  (void)pbl_intc_disable(&rtc->irq);
  prv_putreg(rtc, STM32_RTC_WPR_OFFSET, RTC_WPR_KEY1);
  prv_putreg(rtc, STM32_RTC_WPR_OFFSET, RTC_WPR_KEY2);
}

static void prv_lock(const struct pbl_rtc_stm32 *rtc) {
  prv_putreg(rtc, STM32_RTC_WPR_OFFSET, RTC_WPR_LOCK);
  (void)pbl_intc_enable(&rtc->irq);
}

static int prv_enter_init(const struct pbl_rtc_stm32 *rtc) {
  int ret;

  prv_unlock(rtc);
  pbl_modifyl(0U, RTC_ISR_INIT, rtc->base + STM32_RTC_ISR_OFFSET);
  ret = PBL_POLL_BUSY_US((prv_getreg(rtc, STM32_RTC_ISR_OFFSET) & RTC_ISR_INITF) != 0U, 10U,
                         INIT_TIMEOUT_US);
  if (ret != 0) {
    prv_lock(rtc);
  }

  return ret;
}

static void prv_exit_init(const struct pbl_rtc_stm32 *rtc) {
  pbl_modifyl(RTC_ISR_INIT, 0U, rtc->base + STM32_RTC_ISR_OFFSET);
  prv_lock(rtc);
}

// The calendar is read straight, bypassing the shadow registers that Stop leaves stale: the time
// again until it did not change while the date was read
static int prv_get_time(const struct pbl_rtc *dev, time_t *t) {
  const struct pbl_rtc_stm32 *rtc = prv_rtc(dev);
  uint32_t tr;
  uint32_t dr;

  do {
    tr = prv_getreg(rtc, STM32_RTC_TR_OFFSET);
    dr = prv_getreg(rtc, STM32_RTC_DR_OFFSET);
  } while (tr != prv_getreg(rtc, STM32_RTC_TR_OFFSET));

  *t = prv_tr_dr_secs(tr, dr);

  return 0;
}

// The time fields, laid out the same in the time and alarm registers
static uint32_t prv_time_fields(const struct pbl_tm *tm) {
  return PBL_FIELD_PREP(RTC_TR_ST_MASK, tm->tm_sec / 10) |
         PBL_FIELD_PREP(RTC_TR_SU_MASK, tm->tm_sec % 10) |
         PBL_FIELD_PREP(RTC_TR_MNT_MASK, tm->tm_min / 10) |
         PBL_FIELD_PREP(RTC_TR_MNU_MASK, tm->tm_min % 10) |
         PBL_FIELD_PREP(RTC_TR_HT_MASK, tm->tm_hour / 10) |
         PBL_FIELD_PREP(RTC_TR_HU_MASK, tm->tm_hour % 10);
}

// The time fields and the day of the month
static uint32_t prv_alarm_fields(const struct pbl_tm *tm) {
  return prv_time_fields(tm) | PBL_FIELD_PREP(RTC_ALRMAR_DT_MASK, tm->tm_mday / 10) |
         PBL_FIELD_PREP(RTC_ALRMAR_DU_MASK, tm->tm_mday % 10);
}

// Flags clear on writing 0, others keep their state on writing 1, but initialization mode
static void prv_clear_flags(const struct pbl_rtc_stm32 *rtc, uint32_t flags) {
  prv_putreg(rtc, STM32_RTC_ISR_OFFSET, ~(flags | RTC_ISR_INIT));
}

#ifdef CONFIG_RTC_STM32_TIMER
/*
 * The calendar counts the clock source: the seconds since 2000, times the rate of the sub-second
 * counter, and the sub-seconds. Setting the time moves the calendar, which an offset takes back
 * out of the clock source. Alarm A, matching the sub-seconds too, raises the clock events.
 */

// Seconds since the epoch of a time and date register, working the date out once a minute
static time_t prv_secs(struct pbl_rtc_stm32_state *st, uint32_t tr, uint32_t dr) {
  uint32_t min_tr = tr & ~(RTC_TR_ST_MASK | RTC_TR_SU_MASK);

  if (min_tr != st->min_tr || dr != st->min_dr || st->min_secs == 0) {
    st->min_secs = prv_tr_dr_secs(min_tr, dr);
    st->min_tr = min_tr;
    st->min_dr = dr;
  }

  return st->min_secs +
         prv_bcd(PBL_FIELD_GET(RTC_TR_ST_MASK, tr), PBL_FIELD_GET(RTC_TR_SU_MASK, tr));
}

// The calendar, to the sub-second: the sub-seconds again until they did not change while the
// time and date were read
static void prv_read(const struct pbl_rtc_stm32 *rtc, time_t *secs, uint32_t *frac) {
  uint32_t ssr;
  uint32_t tr;
  uint32_t dr;

  do {
    ssr = prv_getreg(rtc, STM32_RTC_SSR_OFFSET);
    tr = prv_getreg(rtc, STM32_RTC_TR_OFFSET);
    dr = prv_getreg(rtc, STM32_RTC_DR_OFFSET);
  } while (ssr != prv_getreg(rtc, STM32_RTC_SSR_OFFSET) ||
           tr != prv_getreg(rtc, STM32_RTC_TR_OFFSET));

  *secs = prv_secs(rtc->state, tr, dr);
  *frac = rtc->state->prediv_s - PBL_FIELD_GET(RTC_SSR_SS_MASK, ssr);
}

static uint32_t prv_count_raw(const struct pbl_rtc_stm32 *rtc) {
  time_t secs;
  uint32_t frac;

  prv_read(rtc, &secs, &frac);

  return (uint32_t)secs * (rtc->state->prediv_s + 1U) + frac;
}

static uint32_t prv_count(const struct pbl_rtc_stm32 *rtc) {
  return prv_count_raw(rtc) + rtc->state->cs_offset;
}

// Alarm A on the seconds and sub-seconds delta ticks on, less than a minute. The alarm misses a
// match in the tick it is enabled in, so an event that close is raised by software, early at most
// by a tick.
static void prv_timer_arm(const struct pbl_rtc_stm32 *rtc, uint32_t delta) {
  struct pbl_rtc_stm32_state *st = rtc->state;
  uint32_t hz = st->prediv_s + 1U;
  uint32_t frac;
  uint32_t sec;
  time_t secs;

  st->ev_start = prv_count(rtc);
  st->ev_delta = delta;
  prv_read(rtc, &secs, &frac);
  frac += delta;
  sec = (uint32_t)((secs + (time_t)(frac / hz)) % 60);
  frac %= hz;

  prv_unlock(rtc);
  pbl_modifyl(RTC_CR_ALRAE | RTC_CR_ALRAIE, 0U, rtc->base + STM32_RTC_CR_OFFSET);
  (void)PBL_POLL_BUSY_US((prv_getreg(rtc, STM32_RTC_ISR_OFFSET) & RTC_ISR_ALRAWF) != 0U, 1U,
                         INIT_TIMEOUT_US);
  prv_putreg(rtc, STM32_RTC_ALRMAR_OFFSET,
             RTC_ALRMAR_MSK4 | RTC_ALRMAR_MSK3 | RTC_ALRMAR_MSK2 |
                 PBL_FIELD_PREP(RTC_TR_ST_MASK, sec / 10U) |
                 PBL_FIELD_PREP(RTC_TR_SU_MASK, sec % 10U));
  prv_putreg(rtc, STM32_RTC_ALRMASSR_OFFSET,
             PBL_FIELD_PREP(RTC_ALRMSSR_MASKSS_MASK, RTC_ALRMSSR_MASKSS_ALL) |
                 PBL_FIELD_PREP(RTC_ALRMSSR_SS_MASK, st->prediv_s - frac));
  prv_clear_flags(rtc, RTC_ISR_ALRAF);
  pbl_modifyl(0U, RTC_CR_ALRAE | RTC_CR_ALRAIE, rtc->base + STM32_RTC_CR_OFFSET);
  prv_lock(rtc);

  st->ev_forced = prv_count(rtc) - st->ev_start + 1U >= delta;
  atomic_store(&st->ev_armed, true);
  if (st->ev_forced) {
    (void)pbl_intc_trigger(&rtc->irq);
  }
}

static void prv_timer_isr(const struct pbl_rtc_stm32 *rtc) {
  struct pbl_rtc_stm32_state *st = rtc->state;

  bool fired = (prv_getreg(rtc, STM32_RTC_ISR_OFFSET) & RTC_ISR_ALRAF) != 0U;

  if (fired) {
    prv_clear_flags(rtc, RTC_ISR_ALRAF);
  }

  if ((fired || st->ev_forced) && atomic_exchange(&st->ev_armed, false)) {
    pbl_clockevent_handler(st->ce);
  }
}

static const struct pbl_rtc_stm32 *prv_cs_rtc(const struct pbl_clocksource *cs) {
  return PBL_CONTAINER_OF(cs, const struct pbl_rtc_stm32_cs, cs)->rtc;
}

static const struct pbl_rtc_stm32 *prv_ce_rtc(const struct pbl_clockevent *ce) {
  return PBL_CONTAINER_OF(ce, const struct pbl_rtc_stm32_ce, ce)->rtc;
}

static uint32_t prv_cs_read(const struct pbl_clocksource *cs) {
  return prv_count(prv_cs_rtc(cs));
}

static void prv_ce_set_next(const struct pbl_clockevent *ce, uint32_t delta) {
  prv_timer_arm(prv_ce_rtc(ce), delta);
}

static void prv_ce_shutdown(const struct pbl_clockevent *ce) {
  atomic_store(&prv_ce_rtc(ce)->state->ev_armed, false);
}

const struct pbl_clocksource_ops pbl_rtc_stm32_cs_ops = {
  .read = prv_cs_read,
};

const struct pbl_clockevent_ops pbl_rtc_stm32_ce_ops = {
  .set_next = prv_ce_set_next,
  .shutdown = prv_ce_shutdown,
};

int pbl_rtc_stm32_cs_init(const struct pbl_device *dev) {
  const struct pbl_rtc_stm32_cs *cs = PBL_CONTAINER_OF(dev, const struct pbl_rtc_stm32_cs, cs.dev);

  pbl_clocksource_set_hz(&cs->cs, cs->rtc->state->prediv_s + 1U);

  return 0;
}

int pbl_rtc_stm32_ce_init(const struct pbl_device *dev) {
  const struct pbl_rtc_stm32_ce *ce = PBL_CONTAINER_OF(dev, const struct pbl_rtc_stm32_ce, ce.dev);

  ce->rtc->state->ce = &ce->ce;
  pbl_clockevent_set_hz(&ce->ce, ce->rtc->state->prediv_s + 1U);

  return 0;
}
#endif

static void prv_get_range(const struct pbl_rtc *dev, time_t *min, time_t *max) {
  // The calendar holds years 2000 to 2099.
  *min = 946684800LL;  // 2000-01-01 00:00:00 UTC
  *max = 4102444799LL; // 2099-12-31 23:59:59 UTC
}

static int prv_set_time(const struct pbl_rtc *dev, time_t t) {
  const struct pbl_rtc_stm32 *rtc = prv_rtc(dev);
  struct pbl_tm tm;
  int ret;

  pbl_gmtime_r(&t, &tm);

#ifdef CONFIG_RTC_STM32_TIMER
  // The clock source carries on from where it was, and a pending event keeps its time
  pbl_irq_lock();
  uint32_t count = prv_count(rtc);
#endif

  ret = prv_enter_init(rtc);
  if (ret != 0) {
#ifdef CONFIG_RTC_STM32_TIMER
    pbl_irq_unlock();
#endif
    return ret;
  }

  prv_putreg(rtc, STM32_RTC_TR_OFFSET, prv_time_fields(&tm));
  prv_putreg(rtc, STM32_RTC_DR_OFFSET,
             PBL_FIELD_PREP(RTC_DR_DT_MASK, tm.tm_mday / 10) |
                 PBL_FIELD_PREP(RTC_DR_DU_MASK, tm.tm_mday % 10) |
                 PBL_FIELD_PREP(RTC_DR_MT, (tm.tm_mon + 1) / 10) |
                 PBL_FIELD_PREP(RTC_DR_MU_MASK, (tm.tm_mon + 1) % 10) |
                 PBL_FIELD_PREP(RTC_DR_WDU_MASK, tm.tm_wday == 0 ? 7 : tm.tm_wday) |
                 PBL_FIELD_PREP(RTC_DR_YT_MASK, (tm.tm_year % 100) / 10) |
                 PBL_FIELD_PREP(RTC_DR_YU_MASK, tm.tm_year % 10));
  prv_exit_init(rtc);

#ifdef CONFIG_RTC_STM32_TIMER
  rtc->state->cs_offset = count - prv_count_raw(rtc);
  if (atomic_load(&rtc->state->ev_armed)) {
    uint32_t elapsed = count - rtc->state->ev_start;

    prv_timer_arm(rtc, elapsed + PBL_RTC_STM32__MIN_DELTA >= rtc->state->ev_delta
                           ? PBL_RTC_STM32__MIN_DELTA
                           : rtc->state->ev_delta - elapsed);
  }
  pbl_irq_unlock();
#endif

  return 0;
}

// With the write protection lifted
static int prv_alarm_disable(const struct pbl_rtc_stm32 *rtc) {
  pbl_modifyl(RTC_CR_ALRBE | RTC_CR_ALRBIE, 0U, rtc->base + STM32_RTC_CR_OFFSET);
  prv_clear_flags(rtc, RTC_ISR_ALRBF);

  return PBL_POLL_BUSY_US((prv_getreg(rtc, STM32_RTC_ISR_OFFSET) & RTC_ISR_ALRBWF) != 0U, 10U,
                          INIT_TIMEOUT_US);
}

// Alarm B, on the date and time, to the second
static int prv_set_alarm(const struct pbl_rtc *dev, time_t t, pbl_rtc_alarm_callback_t cb,
                         void *user_data) {
  const struct pbl_rtc_stm32 *rtc = prv_rtc(dev);
  struct pbl_tm tm;
  time_t now;
  int ret;

  (void)prv_get_time(dev, &now);
  if (t <= now) {
    return -EINVAL;
  }
  if (t - now > ALARM_MAX_S) {
    return -ERANGE;
  }

  pbl_gmtime_r(&t, &tm);

  prv_unlock(rtc);
  ret = prv_alarm_disable(rtc);
  if (ret == 0) {
    rtc->state->alarm_cb = cb;
    rtc->state->alarm_user_data = user_data;
    prv_putreg(rtc, STM32_RTC_ALRMBR_OFFSET, prv_alarm_fields(&tm));
    prv_putreg(rtc, STM32_RTC_ALRMBSSR_OFFSET, 0U);
    pbl_modifyl(0U, RTC_CR_ALRBE | RTC_CR_ALRBIE, rtc->base + STM32_RTC_CR_OFFSET);
  }
  prv_lock(rtc);

  return ret;
}

static int prv_cancel_alarm(const struct pbl_rtc *dev) {
  const struct pbl_rtc_stm32 *rtc = prv_rtc(dev);
  int ret;

  prv_unlock(rtc);
  ret = prv_alarm_disable(rtc);
  prv_lock(rtc);

  return ret;
}

// The alarm fires once
static void prv_alarm_isr(void *arg) {
  const struct pbl_rtc_stm32 *rtc = arg;
  struct pbl_rtc_stm32_state *st = rtc->state;

#ifdef CONFIG_RTC_STM32_TIMER
  prv_timer_isr(rtc);
#endif

  if ((prv_getreg(rtc, STM32_RTC_ISR_OFFSET) & RTC_ISR_ALRBF) == 0U) {
    return;
  }

  prv_unlock(rtc);
  pbl_modifyl(RTC_CR_ALRBE | RTC_CR_ALRBIE, 0U, rtc->base + STM32_RTC_CR_OFFSET);
  prv_clear_flags(rtc, RTC_ISR_ALRBF);
  prv_lock(rtc);

  if (st->alarm_cb != nullptr) {
    st->alarm_cb(&rtc->rtc, st->alarm_user_data);
  }
}

static int prv_alarm_irq_init(const struct pbl_rtc_stm32 *rtc) {
  int ret;

  ret = pbl_intc_request(&rtc->irq, prv_alarm_isr, (void *)rtc);
  if (ret != 0) {
    return ret;
  }

  return pbl_intc_enable(&rtc->irq);
}

// The calendar keeps counting across resets: it is only set up when its prescaler does not match
// its clock, as on the first boot, or when a reset left it stopped in initialization mode
int pbl_rtc_stm32_init(const struct pbl_device *dev) {
  const struct pbl_rtc_stm32 *rtc = PBL_CONTAINER_OF(dev, const struct pbl_rtc_stm32, rtc.dev);
  uint64_t rate_mhz;
  uint32_t prer;
  int ret;

  ret = pbl_clk_enable(&rtc->pclk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&rtc->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_get_rate(&rtc->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  prer = PBL_FIELD_PREP(RTC_PRER_PREDIV_A_MASK, PREDIV_A) |
         PBL_FIELD_PREP(RTC_PRER_PREDIV_S_MASK,
                        (uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ / (PREDIV_A + 1U)) - 1U);
#ifdef CONFIG_RTC_STM32_TIMER
  rtc->state->prediv_s = PBL_FIELD_GET(RTC_PRER_PREDIV_S_MASK, prer);
#endif

  ret = prv_alarm_irq_init(rtc);
  if (ret != 0) {
    return ret;
  }

  if (prv_getreg(rtc, STM32_RTC_PRER_OFFSET) == prer &&
      (prv_getreg(rtc, STM32_RTC_CR_OFFSET) & RTC_CR_BYPSHAD) != 0U &&
      (prv_getreg(rtc, STM32_RTC_ISR_OFFSET) & RTC_ISR_INIT) == 0U) {
    return 0;
  }

  ret = prv_enter_init(rtc);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(rtc, STM32_RTC_PRER_OFFSET, prer);
  pbl_modifyl(RTC_CR_FMT, RTC_CR_BYPSHAD, rtc->base + STM32_RTC_CR_OFFSET);
  prv_exit_init(rtc);

  return 0;
}

const struct pbl_rtc_ops pbl_rtc_stm32_ops = {
  .get_time = prv_get_time,
  .set_time = prv_set_time,
  .get_range = prv_get_range,
  .set_alarm = prv_set_alarm,
  .cancel_alarm = prv_cancel_alarm,
};

#include PBL_DT_INSTANCES(st_stm32_rtc_rtc)
#ifdef CONFIG_RTC_STM32_TIMER
#include PBL_DT_INSTANCES(st_stm32_rtc_clocksource)
#endif
#include PBL_DT_INSTANCES(st_stm32h7_rtc)
