/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

//! STM32F4 RTC: calendar clock source, alarm A clock event.

#include "stm32_rtc_priv.h"

#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/timer.h>
#include <pbl/drivers/timer/stm32_rtc.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/soc/stm32/clock.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>

#include <hardware/stm32f4_exti.h>
#include <hardware/stm32f4_pwr.h>
#include <hardware/stm32f4_rcc.h>

//! Stock prescalers: LSE / 128 / 256.
#define SUBSEC_HZ STM32_RTC_SUBSEC_HZ
#define PREDIV_S  (SUBSEC_HZ - 1U)
#define PREDIV_A  ((LSE_HZ / SUBSEC_HZ) - 1U)
#define PRER_STOCK                                            \
  (PBL_FIELD_PREP(STM32F4_RTC_PRER_PREDIV_A_MASK, PREDIV_A) | \
   PBL_FIELD_PREP(STM32F4_RTC_PRER_PREDIV_S_MASK, PREDIV_S))
static_assert(LSE_HZ % SUBSEC_HZ == 0U, "the LSE does not divide down to the sub-second rate");

#define LSE_READY_TIMEOUT_MS 5000U
#define RTC_SYNC_TIMEOUT_US  1000U

#define SECONDS_PER_DAY 86400U

#define CALENDAR_READ_RETRIES 3U

//! Clock source minus calendar count.
static int64_t s_offset;
//! Last clock source value and its registers.
static uint64_t s_last_now;
static uint32_t s_last_ssr;
static uint32_t s_last_tr;
//! Registers of the last calendar count.
static uint32_t s_read_ssr;
static uint32_t s_read_tr;
//! Mixed calendar reads, backward clock source reads.
static uint32_t s_mixed;
static uint32_t s_backward;
//! Stock configuration restored at init.
static bool s_restored_stock;
static bool s_started;

bool stm32_rtc_restored_stock_config(void) {
  return s_restored_stock;
}
static inline uint32_t prv_bdcr_get(void) {
  return pbl_readl(PBL_DT_REG_RCC + STM32F4_RCC_BDCR_OFFSET);
}

static inline void prv_bdcr_put(uint32_t value) {
  pbl_writel(value, PBL_DT_REG_RCC + STM32F4_RCC_BDCR_OFFSET);
}

static uint32_t prv_bcd2bin(uint32_t bcd) {
  return ((bcd >> 4) * 10U) + (bcd & 0xFU);
}

//! Days from 2000-01-01 to the date, for years 2000-2099.
static uint32_t prv_days_since_2000(uint32_t year, uint32_t month, uint32_t day) {
  // Days from civil, years from March
  const uint32_t y = (2000U + year) - ((month <= 2U) ? 1U : 0U);
  const uint32_t era = y / 400U;
  const uint32_t yoe = y - (era * 400U);
  const uint32_t doy = ((153U * ((month > 2U) ? (month - 3U) : (month + 9U))) + 2U) / 5U + day - 1U;
  const uint32_t doe = (yoe * 365U) + (yoe / 4U) - (yoe / 100U) + doy;
  // 2000-01-01
  return (era * 146097U) + doe - 730425U;
}

//! Shadow register resync.
static void prv_sync(void) {
  prv_wp_unlock();
  prv_putreg(STM32F4_RTC_ISR_OFFSET, ISR_CLEAR(STM32F4_RTC_ISR_RSF));
  prv_wp_lock();
  (void)stm32_rtc_wait(STM32F4_RTC_ISR_RSF);
}

//! Calendar shadow registers, read until stable. IRQs masked.
static void prv_calendar_read_shadow(uint32_t *ssr, uint32_t *tr, uint32_t *dr) {
  uint32_t prev_ssr = prv_getreg(STM32F4_RTC_SSR_OFFSET);
  uint32_t prev_tr = prv_getreg(STM32F4_RTC_TR_OFFSET);
  uint32_t prev_dr = prv_getreg(STM32F4_RTC_DR_OFFSET);

  for (unsigned int i = 0U; i < CALENDAR_READ_RETRIES; i++) {
    *ssr = prv_getreg(STM32F4_RTC_SSR_OFFSET);
    *tr = prv_getreg(STM32F4_RTC_TR_OFFSET);
    *dr = prv_getreg(STM32F4_RTC_DR_OFFSET);

    // SSR counts down within a second
    const bool same_second = (*tr == prev_tr) && (*dr == prev_dr);
    const bool counted_down = *ssr <= prev_ssr;
    if (same_second && counted_down) {
      return;
    }
    if (same_second || counted_down) {
      // One read mixed two instants
      s_mixed++;
    }
    prev_ssr = *ssr;
    prev_tr = *tr;
    prev_dr = *dr;
  }
}

//! Read the calendar, interrupts masked.
static void prv_calendar_read(uint32_t *ssr, uint32_t *tr, uint32_t *dr) {
  prv_calendar_read_shadow(ssr, tr, dr);
  if (*ssr != PREDIV_S) {
    return;
  }

  prv_sync();
  *ssr = prv_getreg(STM32F4_RTC_SSR_OFFSET);
  *tr = prv_getreg(STM32F4_RTC_TR_OFFSET);
  *dr = prv_getreg(STM32F4_RTC_DR_OFFSET);
}

//! Calendar count in 256 Hz cycles since 2000. Interrupts masked.
static uint64_t prv_calendar_count(void) {
  uint32_t ssr;
  uint32_t tr;
  uint32_t dr;

  prv_calendar_read(&ssr, &tr, &dr);
  if (ssr > PREDIV_S) {
    // Past the prescaler after a shift
    ssr = PREDIV_S;
  }

  const uint32_t sec = prv_bcd2bin(PBL_FIELD_GET(STM32F4_RTC_TR_SEC_MASK, tr));
  const uint32_t min = prv_bcd2bin(PBL_FIELD_GET(STM32F4_RTC_TR_MIN_MASK, tr));
  const uint32_t hour = prv_bcd2bin(PBL_FIELD_GET(STM32F4_RTC_TR_HOUR_MASK, tr));
  const uint32_t day = prv_bcd2bin(PBL_FIELD_GET(STM32F4_RTC_DR_DAY_MASK, dr));
  const uint32_t month = prv_bcd2bin(PBL_FIELD_GET(STM32F4_RTC_DR_MONTH_MASK, dr));
  const uint32_t year = prv_bcd2bin(PBL_FIELD_GET(STM32F4_RTC_DR_YEAR_MASK, dr));

  const uint64_t seconds = ((uint64_t)prv_days_since_2000(year, month, day) * SECONDS_PER_DAY) +
                           (hour * 3600U) + (min * 60U) + sec;
  s_read_ssr = ssr;
  s_read_tr = tr;
  return (seconds * SUBSEC_HZ) + (PREDIV_S - ssr);
}

//! Monotonic clock source value. Interrupts masked.
static uint64_t prv_now(void) {
  const uint64_t now = (uint64_t)((int64_t)prv_calendar_count() + s_offset);

  if (now < s_last_now) {
    s_backward++;
    return s_last_now;
  }

  s_last_now = now;
  s_last_ssr = s_read_ssr;
  s_last_tr = s_read_tr;
  return now;
}

int stm32_rtc_wait(uint32_t isr_flag) {
  for (uint32_t us = 0U; us < RTC_SYNC_TIMEOUT_US; us++) {
    if ((prv_getreg(STM32F4_RTC_ISR_OFFSET) & isr_flag) != 0U) {
      return 0;
    }
    pbl_busy_wait_us(1);
  }
  return -ETIMEDOUT;
}

static uint32_t prv_read(const struct pbl_clocksource *cs) {
  return (uint32_t)prv_now();
}

static void prv_alarm_disable(void) {
  prv_modreg(STM32F4_RTC_CR_OFFSET, STM32F4_RTC_CR_ALRAIE | STM32F4_RTC_CR_ALRAE, 0U);
  prv_putreg(STM32F4_RTC_ISR_OFFSET, ISR_CLEAR(STM32F4_RTC_ISR_ALRAF));
  prv_exti_putreg(STM32F4_EXTI_PR_OFFSET, STM32F4_EXTI_LINE_RTC_ALARM);
}

#ifdef CONFIG_TIMER_STM32_RTC_ALARM
//! Sub-second bits compared
#define ALARM_SS_BITS   8U
#define ALARM_MIN_DELTA 3U
#define ALARM_MAX_DELTA (3600U * SUBSEC_HZ)

static uint64_t s_deadline;
static bool s_armed;

static uint32_t prv_bin2bcd(uint32_t bin) {
  return ((bin / 10U) << 4) | (bin % 10U);
}

static void prv_set_next(const struct pbl_clockevent *ce, uint32_t delta) {
  const uint64_t target = prv_calendar_count() + delta;
  const uint64_t seconds = target / SUBSEC_HZ;
  const uint32_t sod = (uint32_t)(seconds % SECONDS_PER_DAY);
  const uint32_t ss = PREDIV_S - (uint32_t)(target % SUBSEC_HZ);

  prv_wp_unlock();
  prv_alarm_disable();
  (void)stm32_rtc_wait(STM32F4_RTC_ISR_ALRAWF);
  // Any date
  prv_putreg(STM32F4_RTC_ALRMAR_OFFSET,
             STM32F4_RTC_ALRMAR_MSK4 |
                 PBL_FIELD_PREP(STM32F4_RTC_TR_HOUR_MASK, prv_bin2bcd(sod / 3600U)) |
                 PBL_FIELD_PREP(STM32F4_RTC_TR_MIN_MASK, prv_bin2bcd((sod / 60U) % 60U)) |
                 PBL_FIELD_PREP(STM32F4_RTC_TR_SEC_MASK, prv_bin2bcd(sod % 60U)));
  prv_putreg(STM32F4_RTC_ALRMASSR_OFFSET,
             PBL_FIELD_PREP(STM32F4_RTC_ALRMASSR_MASKSS_MASK, ALARM_SS_BITS) | ss);
  prv_modreg(STM32F4_RTC_CR_OFFSET, 0U, STM32F4_RTC_CR_ALRAIE | STM32F4_RTC_CR_ALRAE);
  prv_wp_lock();

  s_deadline = target;
  s_armed = true;

  // Match already passed
  if (prv_calendar_count() >= target) {
    pbl_irq_set_pending(PBL_IRQN(RTC_Alarm));
  }
}

static void prv_shutdown(const struct pbl_clockevent *ce) {
  s_armed = false;
  prv_wp_unlock();
  prv_alarm_disable();
  prv_wp_lock();
}
#endif

static const struct pbl_clocksource_ops s_cs_ops = {
  .read = prv_read,
};

#ifdef CONFIG_TIMER_STM32_RTC_ALARM
static const struct pbl_clockevent_ops s_ce_ops = {
  .set_next = prv_set_next,
  .shutdown = prv_shutdown,
};
#endif

#ifdef CONFIG_TIMER_STM32_RTC_ALARM
PBL_DEVICE_STATE_DEFINE(pbl_timer_stm32_rtc_ce);
const struct pbl_clockevent pbl_timer_stm32_rtc_ce =
    PBL_CLOCKEVENT_INIT(pbl_timer_stm32_rtc_ce, "rtc", stm32_rtc_init, nullptr, &s_ce_ops,
                        ALARM_MIN_DELTA, ALARM_MAX_DELTA);

static void prv_alarm_isr(void) {
  const bool fired = (prv_getreg(STM32F4_RTC_ISR_OFFSET) & STM32F4_RTC_ISR_ALRAF) != 0U;

  prv_putreg(STM32F4_RTC_ISR_OFFSET, ISR_CLEAR(STM32F4_RTC_ISR_ALRAF));
  prv_exti_putreg(STM32F4_EXTI_PR_OFFSET, STM32F4_EXTI_LINE_RTC_ALARM);

  // Or pended by set_next
  bool expired = fired;
  if (s_armed && !expired) {
    pbl_irq_lock();
    expired = prv_calendar_count() >= s_deadline;
    pbl_irq_unlock();
  }
  if (s_armed && expired) {
    s_armed = false;
    pbl_clockevent_handler(&pbl_timer_stm32_rtc_ce);
  }
}

PBL_IRQ_CONNECT(RTC_Alarm, PBL_IRQ_PRIO_LOWEST, prv_alarm_isr, , 0);
#endif

PBL_DEVICE_STATE_DEFINE(pbl_timer_stm32_rtc_cs);
const struct pbl_clocksource pbl_timer_stm32_rtc_cs =
    PBL_CLOCKSOURCE_INIT(pbl_timer_stm32_rtc_cs, "rtc", stm32_rtc_init, nullptr, &s_cs_ops, 32);

static void prv_lse_start(void) {
  // Running across resets
  if ((prv_bdcr_get() & STM32F4_RCC_BDCR_LSERDY) != 0U) {
    return;
  }

  // External 32.768 kHz clock
  prv_bdcr_put(prv_bdcr_get() | STM32F4_RCC_BDCR_LSEBYP);
  prv_bdcr_put(prv_bdcr_get() | STM32F4_RCC_BDCR_LSEON);
  for (uint32_t ms = 0U; ms < LSE_READY_TIMEOUT_MS; ms++) {
    if ((prv_bdcr_get() & STM32F4_RCC_BDCR_LSERDY) != 0U) {
      return;
    }
    pbl_busy_wait_us(1000);
  }
}

static int prv_enter_init(void) {
  prv_modreg(STM32F4_RTC_ISR_OFFSET, 0U, STM32F4_RTC_ISR_INIT);
  return stm32_rtc_wait(STM32F4_RTC_ISR_INITF);
}

static void prv_exit_init(void) {
  prv_modreg(STM32F4_RTC_ISR_OFFSET, STM32F4_RTC_ISR_INIT, 0U);
}

void stm32_rtc_resync(void) {
  prv_sync();
}

int stm32_rtc_calendar_set(uint32_t tr, uint32_t dr) {
  int ret;

  pbl_irq_lock();
  // Clock source continuous across the change
  const uint64_t before = prv_now();
  [[maybe_unused]] const int64_t old_offset = s_offset;

  prv_wp_unlock();
  ret = prv_enter_init();
  if (ret == 0) {
    prv_putreg(STM32F4_RTC_TR_OFFSET, tr);
    prv_putreg(STM32F4_RTC_DR_OFFSET, dr);
    prv_exit_init();
  }
  prv_wp_lock();
  stm32_rtc_resync();

  s_offset = (int64_t)before - (int64_t)prv_calendar_count();
#ifdef CONFIG_TIMER_STM32_RTC_ALARM
  // Re-arm for the time left
  if (s_armed) {
    const int64_t left = (int64_t)s_deadline + old_offset - (int64_t)before;
    prv_set_next(&pbl_timer_stm32_rtc_ce, (uint32_t)PBL_MAX(left, (int64_t)ALARM_MIN_DELTA));
  }
#endif
  pbl_irq_unlock();

  return ret;
}

void stm32_rtc_calendar_get_subsec(uint32_t *tr, uint32_t *dr, uint32_t *subsec) {
  uint32_t ssr;

  pbl_irq_lock();
  prv_calendar_read(&ssr, tr, dr);
  pbl_irq_unlock();
  *subsec = PREDIV_S - PBL_MIN(ssr, PREDIV_S);
}

void stm32_rtc_calendar_get(uint32_t *tr, uint32_t *dr) {
  uint32_t ssr;

  pbl_irq_lock();
  prv_calendar_read(&ssr, tr, dr);
  pbl_irq_unlock();
}

// Shared by both devices
int stm32_rtc_init(const struct pbl_device *dev) {
  if (!s_started) {
    // Backup domain write access
    soc_stm32_clock_set(SOC_STM32_APB1, STM32F4_RCC_APB1ENR_PWREN, true);
    pbl_writel(pbl_readl(PBL_DT_REG_PWRCFG + STM32F4_PWR_CR_OFFSET) | STM32F4_PWR_CR_DBP,
               PBL_DT_REG_PWRCFG + STM32F4_PWR_CR_OFFSET);

    prv_lse_start();
    if ((prv_bdcr_get() & STM32F4_RCC_BDCR_RTCEN) == 0U) {
      prv_bdcr_put((prv_bdcr_get() & ~STM32F4_RCC_BDCR_RTCSEL_MASK) |
                   PBL_FIELD_PREP(STM32F4_RCC_BDCR_RTCSEL_MASK, STM32F4_RCC_BDCR_RTCSEL_LSE));
      prv_bdcr_put(prv_bdcr_get() | STM32F4_RCC_BDCR_RTCEN);
    }

    prv_wp_unlock();
    // Stock set-up: 127/255, 24-hour, shadow registers
    if ((prv_getreg(STM32F4_RTC_PRER_OFFSET) != PRER_STOCK) ||
        ((prv_getreg(STM32F4_RTC_CR_OFFSET) & (STM32F4_RTC_CR_BYPSHAD | STM32F4_RTC_CR_FMT)) !=
         0U)) {
      if (prv_enter_init() == 0) {
        prv_putreg(STM32F4_RTC_PRER_OFFSET,
                   PBL_FIELD_PREP(STM32F4_RTC_PRER_PREDIV_S_MASK, PREDIV_S));
        prv_putreg(STM32F4_RTC_PRER_OFFSET, PRER_STOCK);
        prv_modreg(STM32F4_RTC_CR_OFFSET, STM32F4_RTC_CR_FMT | STM32F4_RTC_CR_BYPSHAD, 0U);
        prv_exit_init();
        s_restored_stock = true;
      }
    }
    // Both event sources off
    prv_alarm_disable();
    prv_modreg(STM32F4_RTC_CR_OFFSET, STM32F4_RTC_CR_WUTIE | STM32F4_RTC_CR_WUTE, 0U);
    prv_putreg(STM32F4_RTC_ISR_OFFSET, ISR_CLEAR(STM32F4_RTC_ISR_WUTF));
    prv_exti_putreg(STM32F4_EXTI_PR_OFFSET, STM32F4_EXTI_LINE_RTC_WAKEUP);
    prv_wp_lock();
    stm32_rtc_resync();

#ifdef CONFIG_TIMER_STM32_RTC_ALARM
    prv_exti_modreg(STM32F4_EXTI_RTSR_OFFSET, 0U, STM32F4_EXTI_LINE_RTC_ALARM);
    prv_exti_modreg(STM32F4_EXTI_FTSR_OFFSET, STM32F4_EXTI_LINE_RTC_ALARM, 0U);
    prv_exti_modreg(STM32F4_EXTI_IMR_OFFSET, 0U, STM32F4_EXTI_LINE_RTC_ALARM);
    pbl_irq_enable(PBL_IRQN(RTC_Alarm));
#endif

    s_started = true;
  }

  if (dev == &pbl_timer_stm32_rtc_cs.dev) {
    pbl_clocksource_set_hz(&pbl_timer_stm32_rtc_cs, SUBSEC_HZ);
  }
#ifdef CONFIG_TIMER_STM32_RTC_ALARM
  else {
    pbl_clockevent_set_hz(&pbl_timer_stm32_rtc_ce, SUBSEC_HZ);
  }
#endif

  return 0;
}
