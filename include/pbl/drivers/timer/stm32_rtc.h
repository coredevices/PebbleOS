/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/timer/driver.h>

//! @file stm32_rtc.h
//! STM32F4 RTC calendar, shared by the system timer and RTC device.

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clocksource pbl_timer_stm32_rtc_cs;
#if defined(CONFIG_TIMER_STM32_RTC_ALARM)
extern const struct pbl_clockevent pbl_timer_stm32_rtc_ce;
#endif
/** @endcond */

//! The RTC clock source.
#define STM32_RTC_CLOCKSOURCE (&pbl_timer_stm32_rtc_cs)

#if defined(CONFIG_TIMER_STM32_RTC_ALARM)
//! The RTC clock event device.
#define STM32_RTC_CLOCKEVENT (&pbl_timer_stm32_rtc_ce)
#endif

//! Sub-second counter rate, as the stock firmware.
#define STM32_RTC_SUBSEC_HZ 256U

/**
 * @brief Resynchronize the calendar's shadow registers.
 *
 * Interrupts masked.
 */
void stm32_rtc_resync(void);

static inline void stm32_rtc_event_check(void) {
}

/**
 * @brief Whether init restored the stock configuration.
 */
bool stm32_rtc_restored_stock_config(void);

/**
 * @brief Set the calendar, keeping the system clock source continuous.
 *
 * @param tr Time register value (BCD, 24-hour).
 * @param dr Date register value (BCD).
 * @return 0 or a negative errno.
 */
int stm32_rtc_calendar_set(uint32_t tr, uint32_t dr);

/**
 * @brief Read the calendar.
 *
 * @param[out] tr Time register value (BCD, 24-hour).
 * @param[out] dr Date register value (BCD).
 */
void stm32_rtc_calendar_get(uint32_t *tr, uint32_t *dr);

/**
 * @brief Read the calendar and the fraction of its current second.
 *
 * @param[out] tr Time register value (BCD, 24-hour).
 * @param[out] dr Date register value (BCD).
 * @param[out] subsec Time into the current second, in 1/STM32_RTC_SUBSEC_HZ s.
 */
void stm32_rtc_calendar_get_subsec(uint32_t *tr, uint32_t *dr, uint32_t *subsec);
