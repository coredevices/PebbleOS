/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/section.h>
#include <pbl/kernel/time.h>

#include <pbl_test.h>

static uint64_t s_uptime_us;
static uint64_t s_residency_us[PBL_IDLE_STATES_MAX];

uint64_t pbl_uptime_ticks(void) {
  return (s_uptime_us * PBL_TICK_HZ) / 1000000U;
}

uint64_t pbl_idle_residency_us(pbl_idle_state_id_t state) {
  pbl_test_assert_lt(state, PBL_IDLE_STATES_MAX);
  return s_residency_us[state];
}

static uint32_t s_metrics[PBL_ANALYTICS_KEY_COUNT];

void sys_pbl_analytics_set_unsigned(enum pbl_analytics_key key, uint32_t value) {
  s_metrics[key] = value;
}

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_analytics_collector, analytics);

static void prv_collect(void) {
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_collector, analytics, collector) {
    collector->collect();
  }
}

// Advance the clock by whole seconds, so ticks convert back exactly.
static void prv_advance(uint64_t total_s, const uint64_t idle_ms[PBL_IDLE_STATES_MAX]) {
  s_uptime_us += total_s * 1000000U;
  for (size_t i = 0; i < PBL_IDLE_STATES_MAX; i++) {
    s_residency_us[i] += idle_ms[i] * 1000U;
  }
}

PBL_TEST_SETUP(idle_cpu_stats) {
  memset(s_metrics, 0xff, sizeof(s_metrics));
  // Start each test from a fresh baseline.
  prv_collect();
}

PBL_TEST(idle_cpu_stats, residency_percentages) {
  prv_advance(10, (const uint64_t[PBL_IDLE_STATES_MAX]){1000, 2000, 5000, 0});
  prv_collect();
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(cpu_sleep0_pct)], 1000);
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(cpu_sleep1_pct)], 2000);
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(cpu_sleep2_pct)], 5000);
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(cpu_running_pct)], 2000);

  // Only the time since the last collection counts.
  prv_advance(4, (const uint64_t[PBL_IDLE_STATES_MAX]){0, 0, 0, 1000});
  prv_collect();
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(cpu_sleep0_pct)], 0);
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(cpu_sleep2_pct)], 0);
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(cpu_running_pct)], 7500);
}

PBL_TEST(idle_cpu_stats, idle_beyond_total) {
  // Residency counted past the uptime: never running, never over 100%.
  prv_advance(1, (const uint64_t[PBL_IDLE_STATES_MAX]){1500, 0, 0, 0});
  prv_collect();
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(cpu_running_pct)], 0);
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(cpu_sleep0_pct)], 10000);
}

PBL_TEST(idle_cpu_stats, no_time_passed) {
  prv_collect();
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(cpu_running_pct)], 0);
  pbl_test_assert_eq(s_metrics[PBL_ANALYTICS_KEY(cpu_sleep0_pct)], 0);
}
