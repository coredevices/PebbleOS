/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/timer.h>

/**
 * @defgroup drivers_timer_driver System timer drivers
 * @ingroup drivers_timer
 * @brief Interface for clock source and clock event drivers.
 *
 * A driver embeds a struct pbl_clocksource or struct pbl_clockevent in its instance, sets it up
 * with PBL_CLOCKSOURCE_INIT() or PBL_CLOCKEVENT_INIT(), implements the operations the kernel
 * calls, sets the rate and reports its events.
 * @{
 */

/** @brief Clock source operations. */
struct pbl_clocksource_ops {
  /** Read the counter. Called with interrupts masked; must not block. */
  uint32_t (*read)(const struct pbl_clocksource *cs);
};

/** @brief Clock source: a free-running counter. */
struct pbl_clocksource {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_clocksource_ops *ops;
  /** Counter mask, 2^bits - 1. */
  uint32_t mask;
};

/** @brief Clock event device operations. */
struct pbl_clockevent_ops {
  /**
   * Raise the event after @p delta cycles, replacing any event pending. Called with interrupts
   * masked; @p delta is within the device limits.
   */
  void (*set_next)(const struct pbl_clockevent *ce, uint32_t delta);
  /** Cancel any event pending. Called with interrupts masked. */
  void (*shutdown)(const struct pbl_clockevent *ce);
};

/** @brief Clock event device: a one-shot timer interrupt. */
struct pbl_clockevent {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_clockevent_ops *ops;
  /** Shortest delay the device can generate, in its cycles. */
  uint32_t min_delta;
  /** Longest delay the device can generate, in its cycles. */
  uint32_t max_delta;
};

/**
 * @brief Clock source initializer.
 *
 * @param sym Symbol of the device instance, with its state defined by PBL_DEVICE_STATE_DEFINE().
 * @param _name Name.
 * @param _init Init function, which must set the rate with pbl_clocksource_set_hz() or
 *              pbl_clocksource_set_mhz().
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _bits Counter width.
 */
#define PBL_CLOCKSOURCE_INIT(sym, _name, _init, _parent, _ops, _bits)                 \
  {                                                                                   \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_clocksource_class), \
    .ops = (_ops),                                                                    \
    .mask = (uint32_t)((1ULL << (_bits)) - 1U),                                       \
  }

/**
 * @brief Clock event device initializer.
 *
 * @param sym Symbol of the device instance, with its state defined by PBL_DEVICE_STATE_DEFINE().
 * @param _name Name.
 * @param _init Init function, which must set the rate with pbl_clockevent_set_hz().
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _min Shortest delay, in cycles.
 * @param _max Longest delay, in cycles.
 */
#define PBL_CLOCKEVENT_INIT(sym, _name, _init, _parent, _ops, _min, _max)            \
  {                                                                                  \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_clockevent_class), \
    .ops = (_ops),                                                                   \
    .min_delta = (_min),                                                             \
    .max_delta = (_max),                                                             \
  }

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_clocksource_class;
extern const struct pbl_device_class pbl_clockevent_class;
/** @endcond */

/**
 * @brief Set the rate of a clock source.
 *
 * Called by the driver from its init, and again whenever the rate changes, for instance after a
 * low-power oscillator calibration. Time stays continuous across changes.
 *
 * @param cs Clock source.
 * @param hz Counter rate.
 */
void pbl_clocksource_set_hz(const struct pbl_clocksource *cs, uint32_t hz);

/**
 * @brief Set the rate of a clock source, with millihertz resolution.
 *
 * As pbl_clocksource_set_hz(), for counters whose rate is not a whole number of hertz, such as a
 * calibrated RC oscillator.
 *
 * @param cs Clock source.
 * @param mhz Counter rate, in millihertz.
 */
void pbl_clocksource_set_mhz(const struct pbl_clocksource *cs, uint64_t mhz);

/**
 * @brief Set the rate of a clock event device.
 *
 * Called by the driver from its init, and again whenever the rate changes.
 *
 * @param ce Clock event device.
 * @param hz Rate of the cycles the device counts delays in.
 */
void pbl_clockevent_set_hz(const struct pbl_clockevent *ce, uint32_t hz);

/**
 * @brief Report a clock event.
 *
 * Called by the driver from its interrupt handler.
 *
 * @param ce Clock event device.
 */
void pbl_clockevent_handler(const struct pbl_clockevent *ce);

/** @} */
