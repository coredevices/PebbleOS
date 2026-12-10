/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/analytics/analytics.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/time.h>
#include <pbl/util/math.h>

PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(cpu_running_pct, 100);
PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(cpu_sleep0_pct, 100);
PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(cpu_sleep1_pct, 100);
PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(cpu_sleep2_pct, 100);

// CPU statistics
///////////////////////////////////////////////////////////

struct cpu_stats {
  uint64_t total_us;
  uint64_t idle_us[PBL_IDLE_STATES_MAX];
};

static struct cpu_stats s_last;

static void prv_snapshot(struct cpu_stats *stats) {
  stats->total_us = (pbl_uptime_ticks() * 1000000U) / PBL_TICK_HZ;
  for (pbl_idle_state_id_t i = 0U; i < PBL_IDLE_STATES_MAX; i++) {
    stats->idle_us[i] = pbl_idle_residency_us(i);
  }
}

// Time spent since the last collection.
static void prv_delta(struct cpu_stats *delta) {
  prv_snapshot(delta);
  delta->total_us -= s_last.total_us;
  for (size_t i = 0; i < PBL_IDLE_STATES_MAX; i++) {
    delta->idle_us[i] -= s_last.idle_us[i];
  }
}

static uint64_t prv_running_us(const struct cpu_stats *delta) {
  uint64_t idle_us = 0U;

  for (size_t i = 0; i < PBL_IDLE_STATES_MAX; i++) {
    idle_us += delta->idle_us[i];
  }

  return (delta->total_us > idle_us) ? (delta->total_us - idle_us) : 0U;
}

static uint16_t prv_pct100(uint64_t part, uint64_t total) {
  return (total > 0U) ? (uint16_t)PBL_MIN((part * 10000U) / total, 10000U) : 0U;
}

static void prv_collect_cpu_stats(void) {
  struct cpu_stats delta;

  prv_delta(&delta);

  PBL_ANALYTICS_SET_UNSIGNED(cpu_running_pct, prv_pct100(prv_running_us(&delta), delta.total_us));
  PBL_ANALYTICS_SET_UNSIGNED(cpu_sleep0_pct, prv_pct100(delta.idle_us[0], delta.total_us));
  PBL_ANALYTICS_SET_UNSIGNED(cpu_sleep1_pct, prv_pct100(delta.idle_us[1], delta.total_us));
  PBL_ANALYTICS_SET_UNSIGNED(cpu_sleep2_pct, prv_pct100(delta.idle_us[2], delta.total_us));

  prv_snapshot(&s_last);
}
PBL_ANALYTICS_COLLECTOR_DEFINE(prv_collect_cpu_stats);
