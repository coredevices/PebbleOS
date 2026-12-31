/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_charger.h"

#include <errno.h>
#include <math.h>
#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/drivers/power/battery.h>
#include <pbl/kernel/time.h>
#include <pbl/util/size.h>

#include <fake_rtc.h>
#include <fake_sys_work.h>
#include <fake_work.h>
#include <nrf_fuel_gauge.h>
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

#define STATE_SIZE 16U
#define MAX_EXT    32

// ---- battery -----------------------------------------------------------------

static const struct pbl_battery s_battery = {
  .charge_full_design_uah = 190000,
  .constant_charge_current_ua = 95000,
  .charge_term_current_ua = 9500,
};

const struct pbl_battery *const BATTERY = &s_battery;

// ---- fuel gauge library ------------------------------------------------------

const size_t nrf_fuel_gauge_state_size = STATE_SIZE;

static struct {
  int init_calls;
  int init_ret[4];
  struct nrf_fuel_gauge_init_parameters init;
  bool init_with_state;
  uint8_t init_state[STATE_SIZE];
  float pct;
  float pct_after_reinit;
  float tte;
  float ttf;
  float last_v;
  float last_i;
  float last_t;
  float last_dt;
  int idle_calls;
  float idle_i;
  int state_get_ret;
  uint8_t state;
  struct {
    enum nrf_fuel_gauge_ext_state_info_type type;
    union nrf_fuel_gauge_ext_state_info_data data;
  } ext[MAX_EXT];
  int num_ext;
  struct nrf_fuel_gauge_runtime_parameters params;
  int param_calls;
} s_fg;

int nrf_fuel_gauge_init(const struct nrf_fuel_gauge_init_parameters *parameters, float *v0) {
  int ret = s_fg.init_ret[s_fg.init_calls < 4 ? s_fg.init_calls : 3];

  pbl_test_assert(v0 == nullptr);
  pbl_test_assert(parameters->model != nullptr);
  pbl_test_assert(parameters->model->capacity == 190.0f);
  s_fg.init = *parameters;
  s_fg.init_with_state = parameters->state != nullptr;
  if (parameters->state != nullptr) {
    memcpy(s_fg.init_state, parameters->state, STATE_SIZE);
  }
  if (s_fg.init_calls > 0) {
    s_fg.pct = s_fg.pct_after_reinit;
  }
  s_fg.init_calls++;
  return ret;
}

float nrf_fuel_gauge_process(float v, float i, float T, float t_delta,
                             struct nrf_fuel_gauge_state_info *state) {
  pbl_test_assert(state == nullptr);
  s_fg.last_v = v;
  s_fg.last_i = i;
  s_fg.last_t = T;
  s_fg.last_dt = t_delta;
  return s_fg.pct;
}

float nrf_fuel_gauge_tte_get(void) {
  return s_fg.tte;
}

float nrf_fuel_gauge_ttf_get(void) {
  return s_fg.ttf;
}

void nrf_fuel_gauge_idle_set(float v, float T, float i_avg) {
  s_fg.idle_calls++;
  s_fg.idle_i = i_avg;
}

int nrf_fuel_gauge_state_get(void *state, size_t size) {
  pbl_test_assert_eq(size, STATE_SIZE);
  if (s_fg.state_get_ret != 0) {
    return s_fg.state_get_ret;
  }
  memset(state, s_fg.state, size);
  return 0;
}

int nrf_fuel_gauge_ext_state_update(enum nrf_fuel_gauge_ext_state_info_type type,
                                    union nrf_fuel_gauge_ext_state_info_data *data) {
  pbl_test_assert(s_fg.num_ext < MAX_EXT);
  s_fg.ext[s_fg.num_ext].type = type;
  if (data != nullptr) {
    s_fg.ext[s_fg.num_ext].data = *data;
  }
  s_fg.num_ext++;
  return 0;
}

void nrf_fuel_gauge_param_adjust(const struct nrf_fuel_gauge_runtime_parameters *params) {
  s_fg.params = *params;
  s_fg.param_calls++;
}

// ---- state store -------------------------------------------------------------

static struct {
  bool saved;
  uint8_t data[STATE_SIZE];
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
  pbl_test_assert_eq(size, STATE_SIZE);
  if (!s_store.saved) {
    return -ENOENT;
  }
  memcpy(state, s_store.data, size);
  return 0;
}

int battery_state_store_save(const void *state, size_t size) {
  pbl_test_assert_eq(size, STATE_SIZE);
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

void sys_pbl_analytics_set_unsigned(enum pbl_analytics_key key, uint32_t value) {
  s_metric_u[key] = value;
}

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_analytics_collector, analytics);

static void prv_collect(void) {
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_collector, analytics, c) {
    c->collect();
  }
}

// ---- helpers -----------------------------------------------------------------

static void prv_force_update(void) {
  struct pbl_delayed_work *timer = battery_state_get_periodic_timer();

  pbl_test_assert(fake_work_is_scheduled(timer));
  fake_work_fire(timer);
  fake_sys_work_callbacks_invoke_pending();
}

static void prv_minute(void) {
  fake_rtc_increment_ticks(60U * PBL_TICK_HZ);
  fake_wallclock_work_advance(60U, 1U);
  fake_sys_work_callbacks_invoke_pending();
}

static void prv_init(void) {
  battery_state_init();
  prv_force_update();
}

// The last update of @p type given to the library, -1 if none
static int prv_last_ext(enum nrf_fuel_gauge_ext_state_info_type type) {
  for (int i = s_fg.num_ext - 1; i >= 0; i--) {
    if (s_fg.ext[i].type == type) {
      return i;
    }
  }
  return -1;
}

static int prv_count_ext(enum nrf_fuel_gauge_ext_state_info_type type) {
  int n = 0;

  for (int i = 0; i < s_fg.num_ext; i++) {
    n += (s_fg.ext[i].type == type) ? 1 : 0;
  }
  return n;
}

static enum nrf_fuel_gauge_charge_state prv_last_charge_state(void) {
  int i = prv_last_ext(NRF_FUEL_GAUGE_EXT_STATE_INFO_CHARGE_STATE_CHANGE);

  pbl_test_assert(i >= 0);
  return s_fg.ext[i].data.charge_state;
}

PBL_TEST_SETUP(battery_state_nrf_fuel_gauge) {
  fake_charger_reset();
  s_num_state_changes = 0U;
  s_last_state = (PreciseBatteryChargeState){};
  fake_rtc_init(1000U, 0);
  s_store = (typeof(s_store)){};
  s_fg = (typeof(s_fg)){.pct = 50.0f, .tte = 3600.0f, .ttf = 1800.0f};
}

PBL_TEST_TEARDOWN(battery_state_nrf_fuel_gauge) {
  fake_sys_work_callbacks_invoke_pending();
  fake_sys_work_callbacks_cleanup();
  fake_work_cleanup();
  fake_wallclock_work_cleanup();
}

// ---- tests -------------------------------------------------------------------

// Runs first: charging waits for the first estimate
PBL_TEST(battery_state_nrf_fuel_gauge, boot_enables_charging_after_the_first_update) {
  battery_state_init();
  pbl_test_assert_eq(s_charger.enable_calls, 0);

  prv_force_update();
  pbl_test_assert_eq(s_charger.enable_calls, 1);
  pbl_test_assert(s_charger.enabled);
}

PBL_TEST(battery_state_nrf_fuel_gauge, init_configures_the_library) {
  s_charger.meas =
      (struct pbl_charger_measurements){.voltage_mv = 3900, .current_ua = 12000, .temp_mc = 30000};

  battery_state_init();

  pbl_test_assert_eq(s_fg.init_calls, 1);
  pbl_test_assert(s_fg.init.v0 == 3.9f);
  pbl_test_assert(s_fg.init.i0 == 0.012f);
  pbl_test_assert(s_fg.init.t0 == 30.0f);
  pbl_test_assert(!s_fg.init_with_state);

  int limit = prv_last_ext(NRF_FUEL_GAUGE_EXT_STATE_INFO_CHARGE_CURRENT_LIMIT);
  int term = prv_last_ext(NRF_FUEL_GAUGE_EXT_STATE_INFO_TERM_CURRENT);

  pbl_test_assert(limit >= 0);
  pbl_test_assert(s_fg.ext[limit].data.charge_current_limit == 0.095f);
  pbl_test_assert(term >= 0);
  pbl_test_assert(s_fg.ext[term].data.charge_term_current == 0.0095f);

  pbl_test_assert_eq(s_fg.param_calls, 1);
  pbl_test_assert(isnan(s_fg.params.a));
  pbl_test_assert(isnan(s_fg.params.d));
  pbl_test_assert(s_fg.params.discard_positive_deltaz);

  pbl_test_assert_eq(prv_last_charge_state(), NRF_FUEL_GAUGE_CHARGE_STATE_IDLE);
  pbl_test_assert_eq(battery_get_charge_state().charge_percent, 50U);
  pbl_test_assert_eq(battery_state_get_soc_cpct(), 5000U);
  pbl_test_assert_eq(battery_state_get_voltage(), 3900U);
}

PBL_TEST(battery_state_nrf_fuel_gauge, percentage_rounds_up) {
  s_fg.pct = 41.2f;

  prv_init();

  pbl_test_assert_eq(battery_get_charge_state().charge_percent, 42U);
  pbl_test_assert_eq(battery_state_get_soc_cpct(), 4120U);

  pbl_test_assert(s_num_state_changes > 0U);
  pbl_test_assert_eq(s_last_state.pct, 42U);
}

PBL_TEST(battery_state_nrf_fuel_gauge, full_only_once_the_charger_terminates) {
  s_fg.pct = 99.4f;
  s_charger.online = true;
  s_charger.status = PBL_CHARGER_STATUS_CONSTANT_VOLTAGE;

  prv_init();

  pbl_test_assert_eq(battery_get_charge_state().charge_percent, 99U);
  pbl_test_assert(battery_get_charge_state().is_charging);

  s_charger.status = PBL_CHARGER_STATUS_FULL;
  battery_state_force_update();
  prv_force_update();

  pbl_test_assert_eq(battery_get_charge_state().charge_percent, 100U);
  pbl_test_assert(!battery_get_charge_state().is_charging);
  pbl_test_assert_eq(s_last_state.pct, 100U);
  pbl_test_assert(!s_last_state.is_charging);
}

PBL_TEST(battery_state_nrf_fuel_gauge, updates_feed_the_measurements) {
  prv_init();

  s_charger.meas =
      (struct pbl_charger_measurements){.voltage_mv = 3800, .current_ua = 15000, .temp_mc = 20000};
  prv_minute();

  pbl_test_assert(s_fg.last_v == 3.8f);
  pbl_test_assert(s_fg.last_i == 0.015f);
  pbl_test_assert(s_fg.last_t == 20.0f);
  pbl_test_assert(s_fg.last_dt == 60.0f);
  pbl_test_assert_eq(battery_state_get_temperature(), 20000);
}

PBL_TEST(battery_state_nrf_fuel_gauge, updates_preserve_fractional_seconds) {
  prv_init();

  fake_rtc_increment_ticks(PBL_TICK_HZ / 2U);
  battery_state_force_update();
  prv_force_update();
  pbl_test_assert(s_fg.last_dt == 0.5f);

  fake_rtc_increment_ticks(PBL_TICK_HZ / 2U);
  prv_minute();
  pbl_test_assert(s_fg.last_dt == 60.5f);
}

PBL_TEST(battery_state_nrf_fuel_gauge, saved_state_is_restored) {
  memset(s_store.data, 0x5a, sizeof(s_store.data));
  s_store.saved = true;

  battery_state_init();

  pbl_test_assert_eq(s_fg.init_calls, 1);
  pbl_test_assert(s_fg.init_with_state);
  pbl_test_assert_eq(s_fg.init_state[0], 0x5a);
  pbl_test_assert_eq(s_store.erases, 0);
}

PBL_TEST(battery_state_nrf_fuel_gauge, rejected_saved_state_is_erased) {
  s_store.saved = true;
  s_fg.init_ret[0] = -EINVAL;
  s_fg.pct_after_reinit = 50.0f;

  battery_state_init();

  pbl_test_assert_eq(s_fg.init_calls, 2);
  pbl_test_assert(!s_fg.init_with_state);
  pbl_test_assert_eq(s_store.erases, 1);
}

PBL_TEST(battery_state_nrf_fuel_gauge, empty_state_at_a_good_voltage_is_dropped) {
  s_store.saved = true;
  s_fg.pct = 0.0f;
  s_fg.pct_after_reinit = 64.0f;

  battery_state_init();

  pbl_test_assert_eq(s_fg.init_calls, 2);
  pbl_test_assert(!s_fg.init_with_state);
  pbl_test_assert_eq(s_store.erases, 1);
  pbl_test_assert_eq(battery_get_charge_state().charge_percent, 64U);
}

PBL_TEST(battery_state_nrf_fuel_gauge, empty_at_a_low_voltage_is_believed) {
  s_charger.meas.voltage_mv = 3299;
  s_fg.pct = 0.0f;

  battery_state_init();

  pbl_test_assert_eq(s_fg.init_calls, 1);
  pbl_test_assert_eq(battery_get_charge_state().charge_percent, 0U);
}

PBL_TEST(battery_state_nrf_fuel_gauge, charger_status_is_told) {
  static const struct {
    enum pbl_charger_status status;
    enum nrf_fuel_gauge_charge_state state;
    bool charging;
  } cases[] = {
    {PBL_CHARGER_STATUS_TRICKLE, NRF_FUEL_GAUGE_CHARGE_STATE_TRICKLE, true},
    {PBL_CHARGER_STATUS_CONSTANT_CURRENT, NRF_FUEL_GAUGE_CHARGE_STATE_CC, true},
    {PBL_CHARGER_STATUS_CONSTANT_VOLTAGE, NRF_FUEL_GAUGE_CHARGE_STATE_CV, true},
    {PBL_CHARGER_STATUS_FULL, NRF_FUEL_GAUGE_CHARGE_STATE_COMPLETE, false},
    {PBL_CHARGER_STATUS_UNKNOWN, NRF_FUEL_GAUGE_CHARGE_STATE_IDLE, false},
  };

  prv_init();
  s_charger.online = true;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(cases); i++) {
    s_charger.status = cases[i].status;
    battery_state_force_update();
    prv_force_update();

    pbl_test_assert_eq(prv_last_charge_state(), cases[i].state);
    pbl_test_assert_eq(battery_get_charge_state().is_charging, cases[i].charging);
  }

  // An unchanged status is told once
  int n = prv_count_ext(NRF_FUEL_GAUGE_EXT_STATE_INFO_CHARGE_STATE_CHANGE);

  prv_minute();
  pbl_test_assert_eq(prv_count_ext(NRF_FUEL_GAUGE_EXT_STATE_INFO_CHARGE_STATE_CHANGE), n);
}

PBL_TEST(battery_state_nrf_fuel_gauge, plugging_is_told) {
  prv_init();

  s_charger.online = true;
  s_charger.status = PBL_CHARGER_STATUS_CONSTANT_CURRENT;
  battery_state_handle_connection_event(true);
  pbl_test_assert_eq(fake_work_timeout_ms(battery_state_get_periodic_timer()), 1000U);
  prv_force_update();

  pbl_test_assert_eq(prv_count_ext(NRF_FUEL_GAUGE_EXT_STATE_INFO_VBUS_CONNECTED), 1);
  PreciseBatteryChargeState state = s_last_state;

  pbl_test_assert(state.is_plugged);
  pbl_test_assert(state.is_charging);

  s_charger.online = false;
  s_charger.status = PBL_CHARGER_STATUS_UNKNOWN;
  battery_state_handle_connection_event(false);
  prv_force_update();

  pbl_test_assert_eq(prv_count_ext(NRF_FUEL_GAUGE_EXT_STATE_INFO_VBUS_DISCONNECTED), 1);
  pbl_test_assert(!s_last_state.is_plugged);
}

PBL_TEST(battery_state_nrf_fuel_gauge, plugged_at_boot_while_charging) {
  s_charger.online = true;
  s_charger.status = PBL_CHARGER_STATUS_CONSTANT_VOLTAGE;

  battery_state_init();

  pbl_test_assert(battery_get_charge_state().is_plugged);
  pbl_test_assert(battery_get_charge_state().is_charging);
  pbl_test_assert_eq(prv_last_charge_state(), NRF_FUEL_GAUGE_CHARGE_STATE_CV);
}

PBL_TEST(battery_state_nrf_fuel_gauge, light_load_assumes_the_idle_current) {
  s_charger.meas.current_ua = 10000;
  prv_init();
  pbl_test_assert_eq(s_fg.idle_calls, 0);

  s_charger.meas.current_ua = 9999;
  prv_minute();
  pbl_test_assert_eq(s_fg.idle_calls, 1);
  pbl_test_assert(s_fg.idle_i == 0.0015f);

  // Measured accurately enough
  s_charger.meas.current_ua = 10000;
  prv_minute();
  pbl_test_assert_eq(s_fg.idle_calls, 1);

  // Not while charging
  s_charger.meas.current_ua = 0;
  s_charger.online = true;
  s_charger.status = PBL_CHARGER_STATUS_CONSTANT_VOLTAGE;
  prv_minute();
  pbl_test_assert_eq(s_fg.idle_calls, 1);

  // On the charger once the charge completes, whatever the measurement reads
  s_charger.meas.current_ua = 28000;
  s_charger.status = PBL_CHARGER_STATUS_FULL;
  prv_minute();
  pbl_test_assert_eq(s_fg.idle_calls, 2);
  pbl_test_assert(s_fg.idle_i == 0.0015f);
}

PBL_TEST(battery_state_nrf_fuel_gauge, time_estimates_follow_the_direction) {
  prv_init();
  prv_collect();
  pbl_test_assert_eq(s_metric_u[PBL_ANALYTICS_KEY(battery_tte_s)], 3600U);

  // An unknown estimate keeps the last one
  s_fg.tte = NAN;
  prv_minute();
  prv_collect();
  pbl_test_assert_eq(s_metric_u[PBL_ANALYTICS_KEY(battery_tte_s)], 3600U);

  // Charging: no time to empty
  s_charger.online = true;
  s_charger.status = PBL_CHARGER_STATUS_CONSTANT_CURRENT;
  s_fg.ttf = NAN;
  prv_minute();
  prv_collect();
  pbl_test_assert_eq(s_metric_u[PBL_ANALYTICS_KEY(battery_tte_s)], 0U);
}

PBL_TEST(battery_state_nrf_fuel_gauge, measurement_errors_skip_the_update) {
  prv_init();
  s_num_state_changes = 0U;

  s_charger.meas_ret = -EIO;
  battery_state_force_update();
  prv_force_update();
  s_charger.meas_ret = 0;
  s_charger.status_ret = -EIO;
  battery_state_force_update();
  prv_force_update();

  pbl_test_assert_eq(s_num_state_changes, 0U);
}

PBL_TEST(battery_state_nrf_fuel_gauge, low_battery_posts_every_half_minute) {
  s_fg.pct = 8.0f;
  prv_init();
  s_num_state_changes = 0U;

  prv_minute();
  prv_minute();

  pbl_test_assert_eq(s_num_state_changes, 2U);
}

PBL_TEST(battery_state_nrf_fuel_gauge, quiet_minutes_post_nothing) {
  prv_init();
  s_num_state_changes = 0U;

  for (int i = 0; i < 5; i++) {
    prv_minute();
  }

  pbl_test_assert_eq(s_num_state_changes, 0U);
}

PBL_TEST(battery_state_nrf_fuel_gauge, state_is_saved_on_changes) {
  s_fg.state = 0x33;
  prv_init();
  pbl_test_assert_eq(s_store.saves, 1);
  pbl_test_assert_eq(s_store.data[0], 0x33);

  for (int i = 0; i < 299; i++) {
    prv_minute();
  }
  pbl_test_assert_eq(s_store.saves, 1);
  prv_minute();
  pbl_test_assert_eq(s_store.saves, 2);

  // A new percentage saves at once
  s_fg.pct = 49.0f;
  prv_minute();
  pbl_test_assert_eq(s_store.saves, 3);
}

PBL_TEST(battery_state_nrf_fuel_gauge, state_errors_keep_running) {
  s_fg.state_get_ret = -EIO;
  prv_init();
  pbl_test_assert_eq(s_store.saves, 0);

  s_fg.state_get_ret = 0;
  s_store.save_ret = -ENOSPC;
  battery_state_force_update();
  prv_force_update();
  pbl_test_assert_eq(s_store.saves, 1);
  pbl_test_assert(!s_store.saved);
  pbl_test_assert(s_num_state_changes > 0U);
}

PBL_TEST(battery_state_nrf_fuel_gauge, heartbeat_reports_the_charge) {
  s_fg.pct = 50.0f;
  prv_init();
  prv_collect();

  s_fg.pct = 30.0f;
  prv_minute();
  s_fg.pct = 40.0f;
  prv_minute();
  prv_collect();

  pbl_test_assert_eq(s_metric_u[PBL_ANALYTICS_KEY(battery_soc_pct_min)], 3000U);
  pbl_test_assert_eq(s_metric_u[PBL_ANALYTICS_KEY(battery_soc_pct)], 4000U);
  pbl_test_assert_eq(s_metric_u[PBL_ANALYTICS_KEY(battery_soc_pct_drop)], 1000U);
  pbl_test_assert_eq(s_metric_u[PBL_ANALYTICS_KEY(battery_voltage)], 3850U);
  pbl_test_assert_eq(sys_battery_get_charge_state().charge_percent, 40U);
}

PBL_TEST(battery_state_nrf_fuel_gauge, updates_queue_once) {
  prv_init();

  battery_state_force_update();
  fake_work_fire(battery_state_get_periodic_timer());
  fake_wallclock_work_advance(60U, 1U);

  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1U);
}
