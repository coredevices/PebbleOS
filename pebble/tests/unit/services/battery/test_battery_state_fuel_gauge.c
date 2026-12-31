/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_charger.h"

#include <errno.h>
#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/drivers/power/battery.h>
#include <pbl/fuel_gauge/fuel_gauge.h>
#include <pbl/kernel/time.h>
#include <pbl/util/size.h>

#include <fake_rtc.h>
#include <fake_sys_work.h>
#include <fake_work.h>
#include <pbl_test.h>
#include <pebble/services/battery/battery_state.h>
#include <pebble/syscalls.h>
#include <services/battery/battery_state_store.h>

// ---- battery state channel --------------------------------------------------

static unsigned int s_num_state_changes;
static PreciseBatteryChargeState s_last_state;

void pbl_wire_publish(struct pbl_wire_channel *chan, void *data) {
  if (chan == &battery_state_chan) {
    s_num_state_changes++;
    s_last_state = battery_get_precise_charge_state();
  }
}

// ---- battery -----------------------------------------------------------------

static const struct pbl_battery_ocv_point s_ocv[] = {
  {3300000, 0},  {3600000, 5},  {3680000, 10}, {3740000, 20}, {3780000, 30}, {3810000, 40},
  {3850000, 50}, {3910000, 60}, {3980000, 70}, {4060000, 80}, {4160000, 90}, {4300000, 100},
};

static struct pbl_battery_ocv_point s_ocv_descending[PBL_ARRAY_SIZE(s_ocv)];

static struct pbl_battery s_battery = {
  .charge_full_design_uah = 190000,
  .internal_resistance_uohm = 300000,
  .constant_charge_current_ua = 190000,
  .charge_term_current_ua = 19000,
  .constant_charge_voltage_uv = 4350000,
  .ocv = s_ocv,
  .ocv_count = PBL_ARRAY_SIZE(s_ocv),
};

const struct pbl_battery *const BATTERY = &s_battery;

// ---- state store -------------------------------------------------------------

static struct {
  bool saved;
  uint8_t data[sizeof(struct pbl_fuel_gauge_state)];
  int saves;
  int erases;
  int save_ret;
} s_store;

int battery_state_store_erase(void) {
  s_store.saved = false;
  s_store.erases++;
  return 0;
}

int battery_state_store_load(void *state, size_t size) {
  pbl_test_assert_eq(size, sizeof(s_store.data));
  if (!s_store.saved) {
    return -ENOENT;
  }
  memcpy(state, s_store.data, size);
  return 0;
}

int battery_state_store_save(const void *state, size_t size) {
  pbl_test_assert_eq(size, sizeof(s_store.data));
  s_store.saves++;
  if (s_store.save_ret != 0) {
    return s_store.save_ret;
  }
  memcpy(s_store.data, state, size);
  s_store.saved = true;
  return 0;
}

// ---- analytics ---------------------------------------------------------------

static uint32_t s_metric_u[PBL_ANALYTICS_KEY_COUNT];
static int32_t s_metric_s[PBL_ANALYTICS_KEY_COUNT];

void sys_pbl_analytics_set_unsigned(enum pbl_analytics_key key, uint32_t value) {
  if (key < PBL_ARRAY_SIZE(s_metric_u)) {
    s_metric_u[key] = value;
  }
}

void sys_pbl_analytics_set_signed(enum pbl_analytics_key key, int32_t value) {
  if (key < PBL_ARRAY_SIZE(s_metric_s)) {
    s_metric_s[key] = value;
  }
}

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_analytics_collector, analytics);

static void prv_collect(void) {
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_collector, analytics, c) {
    c->collect();
  }
}

// ---- helpers -----------------------------------------------------------------

static void prv_set(int32_t mv, int32_t ua) {
  s_charger.meas.voltage_mv = mv;
  s_charger.meas.current_ua = ua;
}

// The periodic timer fires and the update runs
static void prv_force_update(void) {
  struct pbl_delayed_work *timer = battery_state_get_periodic_timer();

  pbl_test_assert(fake_work_is_scheduled(timer));
  fake_work_fire(timer);
  fake_sys_work_callbacks_invoke_pending();
}

// A minute passes, then its sample runs
static void prv_minute(void) {
  fake_rtc_increment_ticks(60U * PBL_TICK_HZ);
  fake_wallclock_work_advance(60U, 1U);
  fake_sys_work_callbacks_invoke_pending();
}

// An hour at 19 mA, a tenth of the capacity, from 50% to 40% of the curve
static void prv_discharge_hour(void) {
  for (int i = 0; i < 60; i++) {
    prv_set(3844 - (i * 40) / 60, 19000);
    prv_minute();
  }
}

static void prv_init(void) {
  battery_state_init();
  prv_force_update();
}

static PreciseBatteryChargeState prv_last_event_state(void) {
  pbl_test_assert(s_num_state_changes > 0U);
  return s_last_state;
}

PBL_TEST_SETUP(battery_state_fuel_gauge) {
  fake_charger_reset();
  s_num_state_changes = 0U;
  s_last_state = (PreciseBatteryChargeState){};
  fake_rtc_init(1000U, 0);
  s_store = (typeof(s_store)){};
  s_battery.ocv = s_ocv;
}

PBL_TEST_TEARDOWN(battery_state_fuel_gauge) {
  fake_sys_work_callbacks_invoke_pending();
  fake_sys_work_callbacks_cleanup();
  fake_work_cleanup();
  fake_wallclock_work_cleanup();
}

// ---- tests -------------------------------------------------------------------

// Runs first: charging waits for the first estimate
PBL_TEST(battery_state_fuel_gauge, boot_enables_charging_after_the_first_update) {
  battery_state_init();
  pbl_test_assert_eq(s_charger.enable_calls, 0);

  prv_force_update();
  pbl_test_assert_eq(s_charger.enable_calls, 1);
  pbl_test_assert(s_charger.enabled);

  prv_minute();
  pbl_test_assert_eq(s_charger.enable_calls, 1);
}

PBL_TEST(battery_state_fuel_gauge, starts_from_the_resting_voltage) {
  battery_state_init();

  BatteryChargeState state = battery_get_charge_state();

  pbl_test_assert_near(state.charge_percent, 50, 1);
  pbl_test_assert(!state.is_plugged);
  pbl_test_assert(!state.is_charging);
  pbl_test_assert_eq(battery_state_get_voltage(), 3850U);
  pbl_test_assert_near(battery_state_get_soc_cpct(), 5000, 100);

  // An update is due now, then a sample every minute
  pbl_test_assert(fake_work_is_scheduled(battery_state_get_periodic_timer()));
  pbl_test_assert_eq(fake_work_timeout_ms(battery_state_get_periodic_timer()), 0U);
  pbl_test_assert(s_fake_wallclock_started[0] != nullptr);
  pbl_test_assert_eq(s_fake_wallclock_started[0]->unit_ms, 60000U);
  pbl_test_assert_eq(s_fake_wallclock_started[0]->every, 1U);
}

PBL_TEST(battery_state_fuel_gauge, descending_curve_reads_the_same) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_ocv); i++) {
    s_ocv_descending[i] = s_ocv[PBL_ARRAY_SIZE(s_ocv) - 1U - i];
  }
  s_battery.ocv = s_ocv_descending;
  prv_set(3980, 0);

  battery_state_init();

  pbl_test_assert_near(battery_get_charge_state().charge_percent, 70, 1);
}

PBL_TEST(battery_state_fuel_gauge, forced_update_posts_the_state) {
  prv_init();

  PreciseBatteryChargeState state = prv_last_event_state();

  pbl_test_assert_near(state.pct, 50, 1);
  pbl_test_assert(!state.is_plugged);
  pbl_test_assert(!state.is_charging);
  pbl_test_assert_eq(state.pct, battery_get_charge_state().charge_percent);
  pbl_test_assert_eq(sys_battery_get_charge_state().charge_percent, state.pct);
}

PBL_TEST(battery_state_fuel_gauge, quiet_minutes_post_nothing) {
  prv_init();
  s_num_state_changes = 0U;

  for (int i = 0; i < 5; i++) {
    prv_minute();
  }

  pbl_test_assert_eq(s_num_state_changes, 0U);
}

PBL_TEST(battery_state_fuel_gauge, discharge_lowers_the_percentage) {
  uint8_t pct;

  prv_init();
  pct = battery_get_charge_state().charge_percent;
  s_num_state_changes = 0U;

  // 19 mA, a tenth of the capacity an hour, for an hour: from 50% to 40% of the curve, less the
  // drop in the internal resistance
  prv_discharge_hour();

  pbl_test_assert_near(battery_get_charge_state().charge_percent, pct - 10, 2);
  pbl_test_assert(s_num_state_changes >= 8U);
  pbl_test_assert(!prv_last_event_state().is_charging);
}

PBL_TEST(battery_state_fuel_gauge, plugging_in_charges) {
  prv_init();

  s_charger.online = true;
  s_charger.status = PBL_CHARGER_STATUS_CONSTANT_CURRENT;
  prv_set(4000, -190000);
  battery_state_handle_connection_event(true);

  // Updated a second later
  pbl_test_assert_eq(fake_work_timeout_ms(battery_state_get_periodic_timer()), 1000U);
  prv_force_update();

  PreciseBatteryChargeState state = prv_last_event_state();

  pbl_test_assert(state.is_plugged);
  pbl_test_assert(state.is_charging);
  pbl_test_assert(battery_get_charge_state().is_charging);

  // Charging never lowers the percentage
  uint8_t pct = battery_get_charge_state().charge_percent;

  for (int i = 0; i < 30; i++) {
    prv_minute();
  }
  pbl_test_assert(battery_get_charge_state().charge_percent > pct);
}

PBL_TEST(battery_state_fuel_gauge, charge_states_map_to_charging) {
  static const struct {
    enum pbl_charger_status status;
    bool charging;
  } cases[] = {
    {PBL_CHARGER_STATUS_TRICKLE, true},          {PBL_CHARGER_STATUS_CONSTANT_CURRENT, true},
    {PBL_CHARGER_STATUS_CONSTANT_VOLTAGE, true}, {PBL_CHARGER_STATUS_FULL, false},
    {PBL_CHARGER_STATUS_UNKNOWN, false},
  };

  prv_init();
  s_charger.online = true;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(cases); i++) {
    s_charger.status = cases[i].status;
    battery_state_force_update();
    prv_force_update();

    pbl_test_assert(battery_get_charge_state().is_plugged);
    pbl_test_assert_eq(battery_get_charge_state().is_charging, cases[i].charging);
  }

  s_charger.online = false;
  battery_state_force_update();
  prv_force_update();
  pbl_test_assert(!battery_get_charge_state().is_plugged);
  pbl_test_assert(!battery_get_charge_state().is_charging);
}

PBL_TEST(battery_state_fuel_gauge, full_charge_reads_full) {
  s_charger.online = true;
  s_charger.status = PBL_CHARGER_STATUS_FULL;
  prv_set(4300, 0);

  prv_init();

  pbl_test_assert_eq(battery_get_charge_state().charge_percent, 100U);
  pbl_test_assert(battery_get_charge_state().is_plugged);
  pbl_test_assert(!battery_get_charge_state().is_charging);
}

PBL_TEST(battery_state_fuel_gauge, topping_up_reads_99_until_the_charger_terminates) {
  s_charger.online = true;
  s_charger.status = PBL_CHARGER_STATUS_CONSTANT_VOLTAGE;
  prv_set(4300, -20000);

  prv_init();

  pbl_test_assert(battery_state_get_soc_cpct() > 9900U);
  pbl_test_assert_eq(battery_get_charge_state().charge_percent, 99U);

  s_charger.status = PBL_CHARGER_STATUS_FULL;
  prv_set(4300, 0);
  battery_state_force_update();
  prv_force_update();

  pbl_test_assert_eq(prv_last_event_state().pct, 100U);
  pbl_test_assert(!prv_last_event_state().is_charging);

  // A recharge while still plugged stays at 100%
  s_charger.status = PBL_CHARGER_STATUS_CONSTANT_VOLTAGE;
  prv_set(4300, -20000);
  battery_state_force_update();
  prv_force_update();

  pbl_test_assert(battery_get_charge_state().is_charging);
  pbl_test_assert_eq(battery_get_charge_state().charge_percent, 100U);
}

PBL_TEST(battery_state_fuel_gauge, plugged_at_boot_while_charging) {
  s_charger.online = true;
  s_charger.status = PBL_CHARGER_STATUS_CONSTANT_CURRENT;

  battery_state_init();

  pbl_test_assert(battery_get_charge_state().is_plugged);
  pbl_test_assert(battery_get_charge_state().is_charging);
}

PBL_TEST(battery_state_fuel_gauge, low_battery_posts_every_half_minute) {
  prv_set(3600, 0);
  prv_init();
  s_num_state_changes = 0U;

  // Under 10%: posted once more than 30 s passed since the last one
  prv_minute();
  pbl_test_assert_eq(s_num_state_changes, 1U);
  prv_minute();
  pbl_test_assert_eq(s_num_state_changes, 2U);
}

PBL_TEST(battery_state_fuel_gauge, measurement_errors_skip_the_update) {
  prv_init();
  s_num_state_changes = 0U;

  s_charger.meas_ret = -EIO;
  battery_state_force_update();
  prv_force_update();
  pbl_test_assert_eq(s_num_state_changes, 0U);

  s_charger.meas_ret = 0;
  s_charger.status_ret = -EIO;
  battery_state_force_update();
  prv_force_update();
  pbl_test_assert_eq(s_num_state_changes, 0U);

  s_charger.status_ret = 0;
  battery_state_force_update();
  prv_force_update();
  pbl_test_assert_eq(s_num_state_changes, 1U);
}

PBL_TEST(battery_state_fuel_gauge, updates_queue_once) {
  prv_init();

  battery_state_force_update();
  fake_work_fire(battery_state_get_periodic_timer());
  fake_wallclock_work_advance(60U, 1U);

  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1U);
}

PBL_TEST(battery_state_fuel_gauge, temperature_and_voltage_follow_the_measurements) {
  prv_init();

  s_charger.meas.temp_mc = 31500;
  prv_set(3800, 5000);
  prv_minute();

  pbl_test_assert_eq(battery_state_get_temperature(), 31500);
  pbl_test_assert_eq(battery_state_get_voltage(), 3800U);
}

PBL_TEST(battery_state_fuel_gauge, state_is_saved_on_changes) {
  prv_init();
  pbl_test_assert_eq(s_store.saves, 1);

  // Unchanged minutes do not save, until about five hours pass
  for (int i = 0; i < 299; i++) {
    prv_minute();
  }
  pbl_test_assert_eq(s_store.saves, 1);
  prv_minute();
  pbl_test_assert_eq(s_store.saves, 2);
}

PBL_TEST(battery_state_fuel_gauge, save_failure_keeps_running) {
  s_store.save_ret = -EIO;

  prv_init();

  pbl_test_assert_eq(s_store.saves, 1);
  pbl_test_assert(!s_store.saved);
  pbl_test_assert(s_num_state_changes > 0U);
}

PBL_TEST(battery_state_fuel_gauge, saved_state_survives_a_reboot) {
  uint8_t pct;

  prv_init();
  prv_discharge_hour();
  pct = battery_get_charge_state().charge_percent;
  pbl_test_assert(s_store.saved);

  // At rest after a reboot the voltage alone reads 47%, but the saved estimate holds
  prv_set(3840, 0);
  battery_state_init();

  pbl_test_assert_eq(s_store.erases, 0);
  pbl_test_assert_near(battery_get_charge_state().charge_percent, pct, 1);
}

PBL_TEST(battery_state_fuel_gauge, saved_state_far_from_the_voltage_is_dropped) {
  prv_init();
  prv_discharge_hour();

  // Another battery, or charged while off
  prv_set(4060, 0);
  battery_state_init();

  pbl_test_assert_near(battery_get_charge_state().charge_percent, 80, 1);
  pbl_test_assert_eq(s_store.erases, 1);
}

PBL_TEST(battery_state_fuel_gauge, foreign_saved_state_is_erased) {
  memset(s_store.data, 0xa5, sizeof(s_store.data));
  s_store.saved = true;

  battery_state_init();

  pbl_test_assert_eq(s_store.erases, 1);
  pbl_test_assert_near(battery_get_charge_state().charge_percent, 50, 1);
}

PBL_TEST(battery_state_fuel_gauge, heartbeat_reports_the_lowest_charge) {
  prv_init();
  prv_collect();
  pbl_test_assert_eq(s_metric_u[PBL_ANALYTICS_KEY(battery_voltage)], 3850U);

  // Down under load, then up again at rest
  for (int i = 0; i < 30; i++) {
    prv_set(3700, 100000);
    prv_minute();
  }
  uint32_t low = battery_state_get_soc_cpct();

  prv_set(3800, 0);
  prv_minute();
  prv_collect();

  pbl_test_assert_eq(s_metric_u[PBL_ANALYTICS_KEY(battery_soc_pct_min)], low);
  pbl_test_assert_eq(s_metric_u[PBL_ANALYTICS_KEY(battery_soc_pct)], battery_state_get_soc_cpct());
  pbl_test_assert_eq(s_metric_u[PBL_ANALYTICS_KEY(battery_voltage)], 3800U);
  pbl_test_assert_eq(s_metric_s[PBL_ANALYTICS_KEY(battery_voltage_delta)], -50);
  pbl_test_assert_eq(s_metric_s[PBL_ANALYTICS_KEY(battery_temp_c)], 25000);
  pbl_test_assert(s_metric_u[PBL_ANALYTICS_KEY(battery_soc_pct_drop)] > 0U);
  pbl_test_assert(s_metric_u[PBL_ANALYTICS_KEY(battery_tte_s)] > 0U);

  // The next heartbeat starts from the current charge
  prv_collect();
  pbl_test_assert_eq(s_metric_u[PBL_ANALYTICS_KEY(battery_soc_pct_min)],
                     battery_state_get_soc_cpct());
  pbl_test_assert_eq(s_metric_u[PBL_ANALYTICS_KEY(battery_soc_pct_drop)], 0U);
}
