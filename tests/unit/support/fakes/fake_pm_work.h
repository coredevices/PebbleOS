/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/kernel/time.h>
#include <pbl/kernel/types.h>
#include <pbl/kernel/work.h>

// The system work queue and clock as runtime power management sees them: work runs, and time
// passes, only when a test says so.

static struct pbl_work *s_fake_pm_kick;
static struct pbl_delayed_work *s_fake_pm_timer;
static uint64_t s_fake_pm_timer_expires;
static uint64_t s_fake_pm_now;

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  (void)q;
  s_fake_pm_kick = work;
  return true;
}

bool pbl_delayed_work_reschedule(struct pbl_workq *q, struct pbl_delayed_work *dwork,
                                 pbl_timeout_t delay) {
  (void)q;
  s_fake_pm_timer = dwork;
  s_fake_pm_timer_expires = s_fake_pm_now + delay.ticks;
  return false;
}

uint64_t pbl_uptime_ticks(void) {
  return s_fake_pm_now;
}

// Run what was submitted, and what that submits
[[maybe_unused]] static void prv_fake_pm_run(void) {
  while (s_fake_pm_kick != nullptr) {
    struct pbl_work *work = s_fake_pm_kick;

    s_fake_pm_kick = nullptr;
    work->fn(work);
  }
}

// Let time pass, running the timer once it expires
[[maybe_unused]] static void prv_fake_pm_advance(pbl_tick_t ticks) {
  s_fake_pm_now += ticks;
  if (s_fake_pm_timer != nullptr && s_fake_pm_now >= s_fake_pm_timer_expires) {
    struct pbl_delayed_work *dwork = s_fake_pm_timer;

    s_fake_pm_timer = nullptr;
    dwork->work.fn(&dwork->work);
  }
  prv_fake_pm_run();
}

[[maybe_unused]] static void prv_fake_pm_reset(void) {
  prv_fake_pm_run();
  s_fake_pm_timer = nullptr;
}
