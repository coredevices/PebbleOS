/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_timer System timer
 * @ingroup drivers
 * @brief Clock source and clock event devices the kernel keeps time with.
 *
 * A clock source is a free-running counter: the kernel reads it to know how much time passed,
 * extending it to 64 bits. A clock event device raises an interrupt after a given number of its
 * cycles, once: the kernel programs it for the next tick while threads run, and for the next
 * timeout when the CPU idles. Drivers know nothing about ticks.
 *
 * The system clock source and clock event device are the roles @ref SYSTEM_CLOCKSOURCE and
 * @ref SYSTEM_CLOCKEVENT, which the board gives; one timer may provide both. The kernel
 * initializes them when the scheduler starts, or earlier through pbl_clocksource_init() and
 * pbl_clockevent_init(). Both must keep running in every idle state the SoC enters.
 *
 * @code{.c}
 * static uint32_t prv_read(const struct pbl_clocksource *cs) {
 *   return pbl_readl(FOO_CNT);
 * }
 *
 * static void prv_set_next(const struct pbl_clockevent *ce, uint32_t delta) {
 *   pbl_writel(pbl_readl(FOO_CNT) + delta, FOO_CMP);
 * }
 *
 * static void prv_isr(void) {
 *   pbl_writel(FOO_EVENT_CMP, FOO_EVENT_CLR);
 *   pbl_clockevent_handler(&s_foo.ce);
 * }
 * @endcode
 * @{
 */

struct pbl_clocksource;
struct pbl_clockevent;

/** @brief The system clock source. */
extern const struct pbl_clocksource *const SYSTEM_CLOCKSOURCE;

/** @brief The system clock event device. */
extern const struct pbl_clockevent *const SYSTEM_CLOCKEVENT;

/**
 * @brief Bring a clock source up.
 *
 * @param cs Clock source.
 * @return 0 on success, or a negative errno.
 */
int pbl_clocksource_init(const struct pbl_clocksource *cs);

/**
 * @brief Read the counter of a clock source.
 *
 * @param cs Clock source.
 * @return Counter value, within pbl_clocksource_get_mask().
 */
uint32_t pbl_clocksource_read(const struct pbl_clocksource *cs);

/**
 * @brief Get the mask of the counter bits of a clock source.
 *
 * @param cs Clock source.
 * @return Mask, the counter wrapping past it.
 */
uint32_t pbl_clocksource_get_mask(const struct pbl_clocksource *cs);

/**
 * @brief Bring a clock event device up.
 *
 * @param ce Clock event device.
 * @return 0 on success, or a negative errno.
 */
int pbl_clockevent_init(const struct pbl_clockevent *ce);

/**
 * @brief Raise the event of a clock event device once, a number of its cycles from now.
 *
 * @param ce Clock event device.
 * @param delta Cycles, from pbl_clockevent_get_min_delta() to pbl_clockevent_get_max_delta().
 */
void pbl_clockevent_set_next(const struct pbl_clockevent *ce, uint32_t delta);

/**
 * @brief Get the shortest delay of a clock event device.
 *
 * @param ce Clock event device.
 * @return Delay, in cycles.
 */
uint32_t pbl_clockevent_get_min_delta(const struct pbl_clockevent *ce);

/**
 * @brief Get the longest delay of a clock event device.
 *
 * @param ce Clock event device.
 * @return Delay, in cycles.
 */
uint32_t pbl_clockevent_get_max_delta(const struct pbl_clockevent *ce);

/** @} */
