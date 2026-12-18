/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "kernel.h"

#include <pbl/drivers/timer/driver.h>
#include <pbl/kernel/fatal.h>
#include <pbl/util/math.h>
#include <pbl/util/units.h>

#define FRAC_BITS    32U
#define TICK_HZ      ((uint64_t)PBL_TICK_HZ)
#define USEC_PER_SEC ((uint64_t)PBL_USEC_PER_SEC)

static const struct pbl_clocksource *s_cs;
static const struct pbl_clockevent *s_ce;
static uint64_t s_cs_mhz;
static uint32_t s_ce_hz;
static bool s_running;

// Furthest a clock event may be programmed, in ticks.
static uint64_t s_max_ticks;

// Ticks per clock source cycle, in 32.32 fixed point.
static uint64_t s_mult;

// Last raw counter value, and the clock source time in ticks plus a 32-bit fraction.
static uint32_t s_cs_last;
static uint64_t s_cs_ticks;
static uint32_t s_cs_frac;

// Wall clock time minus uptime, in microseconds.
static int64_t s_realtime_offset_us;

// Read the counter again before it can wrap, and stay within the device limits.
static void prv_limits_update(void) {
  if (s_cs == nullptr || s_cs_mhz == 0U || s_ce_hz == 0U) {
    return;
  }
  s_max_ticks =
      PBL_MIN(((uint64_t)(pbl_clocksource_get_mask(s_cs) / 2U) * TICK_HZ * 1000U) / s_cs_mhz,
              ((uint64_t)pbl_clockevent_get_max_delta(s_ce) * TICK_HZ) / s_ce_hz);
}

// Brings the clock source time up to date.
static void prv_update(void) {
  uint32_t raw = pbl_clocksource_read(s_cs);
  uint64_t acc = s_cs_frac + ((raw - s_cs_last) & pbl_clocksource_get_mask(s_cs)) * s_mult;

  s_cs_last = raw;
  s_cs_ticks += acc >> FRAC_BITS;
  s_cs_frac = (uint32_t)acc;
}

// Clock source time in microseconds.
static uint64_t prv_now_us(void) {
  prv_update();

  return (s_cs_ticks * 1000000U + (((uint64_t)s_cs_frac * 1000000U) >> FRAC_BITS)) / TICK_HZ;
}

// Uptime in microseconds, also before the clock source runs.
static uint64_t prv_uptime_us(void) {
  if (!s_running) {
    return (sched_uptime_ticks() * 1000000U) / TICK_HZ;
  }

  return prv_now_us();
}

// Returns whether time moved on.
static bool prv_announce(void) {
  uint64_t announced = sched_uptime_ticks();

  prv_update();
  if (s_cs_ticks <= announced) {
    return false;
  }
  sched_announce(s_cs_ticks - announced);
  return true;
}

// Raise the next clock event at the start of tick @p ticks.
static void prv_program(uint64_t ticks) {
  uint64_t whole;
  uint32_t frac;
  uint64_t delta;

  prv_update();
  if (ticks <= s_cs_ticks) {
    whole = 0U;
    frac = 0U;
  } else if (ticks - s_cs_ticks > s_max_ticks) {
    whole = s_max_ticks;
    frac = 0U;
  } else {
    // Ticks to go, minus the fraction of the current one already elapsed.
    whole = ticks - s_cs_ticks;
    frac = 0U;
    if (s_cs_frac != 0U) {
      whole--;
      frac = (uint32_t)(-s_cs_frac);
    }
  }

  delta = whole * s_ce_hz + (((uint64_t)frac * s_ce_hz + UINT32_MAX) >> FRAC_BITS);
  delta = (delta + TICK_HZ - 1U) / TICK_HZ;
  delta = PBL_CLAMP(delta, pbl_clockevent_get_min_delta(s_ce), pbl_clockevent_get_max_delta(s_ce));

  pbl_clockevent_set_next(s_ce, (uint32_t)delta);
}

void pbl_clocksource_set_mhz(const struct pbl_clocksource *cs, uint64_t mhz) {
  PBL_ASSERTN(mhz != 0U);

  if (cs != SYSTEM_CLOCKSOURCE) {
    return;
  }

  unsigned int key = arch_irq_lock();
  if (s_running) {
    prv_update();
  }
  s_cs_mhz = mhz;
  s_mult = ((TICK_HZ * 1000U) << FRAC_BITS) / mhz;
  prv_limits_update();
  arch_irq_unlock(key);
}

void pbl_clocksource_set_hz(const struct pbl_clocksource *cs, uint32_t hz) {
  pbl_clocksource_set_mhz(cs, (uint64_t)hz * 1000U);
}

void pbl_clockevent_set_hz(const struct pbl_clockevent *ce, uint32_t hz) {
  PBL_ASSERTN(hz != 0U);

  if (ce != SYSTEM_CLOCKEVENT) {
    return;
  }

  unsigned int key = arch_irq_lock();
  s_ce_hz = hz;
  prv_limits_update();
  arch_irq_unlock(key);
}

void pbl_clockevent_handler(const struct pbl_clockevent *ce) {
  bool ticked = false;

  unsigned int key = arch_irq_lock();
  if (s_running && ce == s_ce) {
    ticked = prv_announce();
    prv_program(sched_uptime_ticks() + 1U);
  }
  arch_irq_unlock(key);

  timeout_expire();
  if (ticked) {
    sched_slice();
  }
}

void timekeeping_start(void) {
  int ret;

  s_cs = SYSTEM_CLOCKSOURCE;
  s_ce = SYSTEM_CLOCKEVENT;

  ret = pbl_clocksource_init(s_cs);
  if (ret != 0) {
    pbl_panic("clocksource: %d", ret);
  }
  ret = pbl_clockevent_init(s_ce);
  if (ret != 0) {
    pbl_panic("clockevent: %d", ret);
  }
  PBL_ASSERTN(s_cs_mhz != 0U && s_ce_hz != 0U);

  unsigned int key = arch_irq_lock();
  s_cs_last = pbl_clocksource_read(s_cs);
  s_cs_ticks = sched_uptime_ticks();
  s_cs_frac = 0U;
  prv_limits_update();
  s_running = true;
  prv_program(s_cs_ticks + 1U);
  arch_irq_unlock(key);
}

void timekeeping_announce(void) {
  unsigned int key = arch_irq_lock();
  (void)prv_announce();
  arch_irq_unlock(key);
}

uint64_t timekeeping_idle_begin(pbl_tick_t ticks, pbl_tick_t exit_ticks) {
  uint64_t wake = UINT64_MAX / 2U;
  uint64_t now_us;

  unsigned int key = arch_irq_lock();
  if (ticks != PBL_TICK_FOREVER) {
    wake = sched_uptime_ticks() + ticks - PBL_MIN(exit_ticks, ticks - 1U);
  }
  prv_program(wake);
  now_us = prv_now_us();
  arch_irq_unlock(key);

  return now_us;
}

uint64_t timekeeping_idle_end(void) {
  uint64_t now_us;
  uint64_t now;

  unsigned int key = arch_irq_lock();
  now_us = prv_now_us();
  (void)prv_announce();
  // Programming drops the tick that woke the CPU up, and only the ISR expires timeouts.
  now = sched_uptime_ticks();
  prv_program(timeout_ticks_until_next() == 0U ? now : now + 1U);
  arch_irq_unlock(key);

  return now_us;
}

uint64_t pbl_uptime_us(void) {
  uint64_t us;

  unsigned int key = arch_irq_lock();
  us = prv_uptime_us();
  arch_irq_unlock(key);

  return us;
}

uint64_t pbl_realtime_ms(void) {
  int64_t us;

  unsigned int key = arch_irq_lock();
  us = (int64_t)prv_uptime_us() + s_realtime_offset_us;
  arch_irq_unlock(key);

  return (us > 0) ? (uint64_t)us / 1000U : 0U;
}

time_t pbl_realtime(void) {
  const uint64_t secs = pbl_realtime_ms() / 1000U;

  return (time_t)secs;
}

void pbl_realtime_set(time_t t) {
  unsigned int key = arch_irq_lock();
  const uint64_t old_ms = pbl_realtime_ms();
  s_realtime_offset_us = (int64_t)t * 1000000 - (int64_t)prv_uptime_us();
  wallclock_clock_set(old_ms, pbl_realtime_ms());
  arch_irq_unlock(key);
}

uint64_t timekeeping_realtime_to_ticks(uint64_t realtime_ms) {
  const uint64_t realtime_us = realtime_ms * 1000U;
  const int64_t uptime_us = (int64_t)realtime_us - s_realtime_offset_us;

  if (uptime_us <= 0) {
    return 0U;
  }
  // Rounded up, so the wall clock has reached it by then.
  return (((uint64_t)uptime_us * TICK_HZ) + USEC_PER_SEC - 1U) / USEC_PER_SEC;
}
