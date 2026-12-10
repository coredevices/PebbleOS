/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/syscall.h>

#include <pebble/services/battery/battery_state.h>

#ifdef CONFIG_CHARGER
#include <pbl/kernel/time.h>

#ifdef CONFIG_CHARGER_SIM
#include <pbl/drivers/power/charger/sim.h>
#endif

#include <pbl/analytics/analytics.h>
#include <pbl/drivers/power/charger.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>
#include <pbl/util/ratio.h>

#include <kernel/events.h>
#include <pebble/services/battery/battery_charger.h>
#include <pebble/services/battery/battery_curve.h>

PBL_LOG_MODULE_DECLARE(service_battery, CONFIG_SERVICE_BATTERY_LOG_LEVEL);

PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(battery_soc_pct, 100);
PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(battery_soc_pct_drop, 100);
PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(battery_voltage, 1000);
PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(battery_voltage_delta, 1000);
PBL_ANALYTICS_METRIC_DEFINE_TIMER(battery_charge_time_ms);
PBL_ANALYTICS_METRIC_DEFINE_TIMER(battery_discharge_duration_ms);

#ifdef DEBUG_BATTERY_STATE
#define BATTERY_SAMPLE_RATE_MS 1000
#else
#define BATTERY_SAMPLE_RATE_MS (60 * 1000)
#endif

typedef void (*EntryFunc)(void);

typedef enum {
  ConnectionStateInvalid,
  ConnectionStateChargingPlugged,
  ConnectionStateDischargingPlugged,
  ConnectionStateDischargingUnplugged
} ConnectionStateID;

typedef struct ConnectionState {
  EntryFunc enter;
} ConnectionState;

static void prv_update_plugged_change(void);
static void prv_update_done_charging(void);

static const ConnectionState s_transitions[] = {
  [ConnectionStateChargingPlugged] = {.enter = prv_update_plugged_change},
  [ConnectionStateDischargingPlugged] = {.enter = prv_update_done_charging},
  [ConnectionStateDischargingUnplugged] = {.enter = prv_update_plugged_change}
};

typedef struct BatteryState {
  uint64_t init_time;
  uint32_t percent;
  uint16_t voltage;
  ConnectionStateID connection;
} BatteryState;

static BatteryState s_last_battery_state;
//! Connection state before the last transition.
static ConnectionStateID s_prev_connection;
static void prv_update_callback(struct pbl_work *work);
static PBL_DELAYED_WORK_DEFINE(s_periodic_timer, prv_update_callback);
//! Whether the next run of the timer is a forced update.
static bool s_force_update;
static int s_analytics_previous_mv = 0;
static uint32_t s_analytics_last_cpct = 0;

static void prv_schedule_update(uint32_t delay, bool force_update);
PreciseBatteryChargeState prv_get_precise_charge_state(const BatteryState *state);

static int prv_get_millivolts(uint16_t *mv) {
  struct pbl_charger_measurements meas;
  int ret;

  ret = pbl_charger_get_measurements(CHARGER, &meas);
  if (ret != 0) {
    return ret;
  }

  *mv = (uint16_t)meas.voltage_mv;

  return 0;
}

static void prv_transition(BatteryState *state, ConnectionStateID next_state) {
  s_prev_connection = state->connection;
  state->connection = next_state;
  s_transitions[state->connection].enter();
}

static void prv_update_plugged_change(void) {
  // If the connection state changed or we finished charging, reset the filter since we're
  // probably switching to a new curve.
  battery_state_reset_filter();

  bool is_charging = battery_charge_controller_thinks_we_are_charging();

  if (is_charging) {
    PBL_ANALYTICS_TIMER_START(battery_charge_time_ms);
    PBL_ANALYTICS_TIMER_STOP(battery_discharge_duration_ms);
  } else {
    bool is_plugged = battery_is_usb_connected();

    PBL_ANALYTICS_TIMER_STOP(battery_charge_time_ms);

    if (!is_plugged) {
      PBL_ANALYTICS_TIMER_START(battery_discharge_duration_ms);
    } else {
      PBL_ANALYTICS_TIMER_STOP(battery_discharge_duration_ms);
    }
  }
}

static void prv_update_done_charging(void) {
  prv_update_plugged_change();

  // Only the end of a charge tells the full voltage: a charger that cannot report its status
  // never charges, and is plugged in at any voltage
  if (s_prev_connection != ConnectionStateChargingPlugged) {
    return;
  }

  // Amount in mV to drop the "Full" voltage by to briefly stay at 100% once unplugged
  const uint16_t BATTERY_FULL_FUDGE_AMOUNT = 10;
  PBL_LOG_DBG("Done charging - Updating curve");
  battery_curve_set_full_voltage(s_last_battery_state.voltage - BATTERY_FULL_FUDGE_AMOUNT);
}

static void battery_state_put_change_event(PreciseBatteryChargeState state) {
  PebbleEvent e = {
    .type = PEBBLE_BATTERY_STATE_CHANGE_EVENT,
    .battery_state = {
      .new_state = state,
    },
  };
  event_put(&e);
}

void battery_state_reset_filter(void) {
  uint16_t mv;

  if (prv_get_millivolts(&mv) == 0) {
    s_last_battery_state.voltage = mv;
  }
  // Reset the stabilization timer in case we encountered a current spike during the reset
  s_last_battery_state.init_time = pbl_uptime_ticks();
}

static uint32_t prv_filter_voltage(uint32_t avg_mv, uint32_t battery_mv) {
  // Basic low-pass filter
  const uint8_t VOLTAGE_FILTER_BETA = 2;
  uint32_t avg = (avg_mv << VOLTAGE_FILTER_BETA);
  avg -= avg_mv;
  avg += battery_mv;
  return avg >> VOLTAGE_FILTER_BETA;
}

static bool prv_is_stable(const BatteryState *state) {
  // After a reboot, we typically source a lot of current which can drastically impact
  // our mV readings due to the internal resistance of the battery. We use the
  // system_likely_stabilized flag as an indicator of how trustworthy our readings are
  const uint64_t STABLE_TICKS = 3 * 60 * PBL_TICK_HZ;
  uint64_t elapsed_ticks = pbl_uptime_ticks() - state->init_time;
  return elapsed_ticks > STABLE_TICKS;
}

static ConnectionStateID prv_get_connection_state(void) {
  const bool charging = battery_charge_controller_thinks_we_are_charging();
  const bool plugged_in = battery_is_usb_connected();

  if (plugged_in) {
    if (charging) {
      return ConnectionStateChargingPlugged;
    } else {
      return ConnectionStateDischargingPlugged;
    }
  } else {
    if (charging) {
      // Since we can't be charging and disconnected,
      // just log a warning and pretend we aren't charging.
      PBL_LOG_WRN("PMIC reported charging while unplugged - ignoring");
    }
    return ConnectionStateDischargingUnplugged;
  }
}

static void prv_update_state(void *force_update) {
  bool forced = (bool)force_update;

  // Driver communication

  bool state_changed = false;
  ConnectionStateID next_state = prv_get_connection_state();
  if (s_last_battery_state.connection != next_state) {
    // Do not allow DischargingPlugged -> ChargingPlugged state
    if ((s_last_battery_state.connection != ConnectionStateDischargingPlugged) ||
        (next_state != ConnectionStateChargingPlugged)) {
      prv_transition(&s_last_battery_state, next_state);
      state_changed = true;
    }
  }

  // A failed measurement is skipped, not averaged in
  uint16_t mv;
  if (prv_get_millivolts(&mv) == 0) {
    s_last_battery_state.voltage = s_last_battery_state.voltage == 0U
                                       ? mv
                                       : prv_filter_voltage(s_last_battery_state.voltage, mv);
  }
  bool charging = (s_last_battery_state.connection == ConnectionStateChargingPlugged);

  // Update Percent & Filtering

  const uint32_t ALWAYS_UPDATE_THRESHOLD = pbl_ratio32_from_percent(10);
  bool likely_stable = prv_is_stable(&s_last_battery_state);

  uint32_t new_charge_percent =
      battery_curve_sample_ratio32_charge_percent(s_last_battery_state.voltage, charging);
  // Allow updates iff:
  // - We are charging
  // - We are discharging and:
  //    - The readings have stabilized and the battery percent did not go up
  //    - The readings have not yet stabilized
  // TL;DR: Allow updates unless we're stable and discharging but the % went up.
  if (!charging && likely_stable && new_charge_percent > s_last_battery_state.percent) {
    // It's okay to return early since any connection/plugged changes will reset the filter,
    // so we won't catch those.
    return;
  }

  s_last_battery_state.percent = new_charge_percent;

  PBL_LOG_DBG("mV Raw: %" PRIu16 " Ratio: %" PRIu32 " Percent: %" PRIu32,
              s_last_battery_state.voltage, s_last_battery_state.percent,
              pbl_ratio32_to_percent(s_last_battery_state.percent));

  if (forced || likely_stable || s_last_battery_state.percent <= ALWAYS_UPDATE_THRESHOLD ||
      charging || state_changed) {
    battery_state_put_change_event(prv_get_precise_charge_state(&s_last_battery_state));
  }
}

static void prv_update_callback(struct pbl_work *work) {
  // Running the battery monitor on the high priority queue is not a good idea because
  // we could be sampling right in the middle of a flash erase, etc. Therefore,
  // dispatch to a lower priority task
  pbl_sys_work_call(prv_update_state, (void *)s_force_update);

  // Reschedule ourselves again so we create a loop
  prv_schedule_update(BATTERY_SAMPLE_RATE_MS, false);
}

static void prv_schedule_update(uint32_t delay, bool force_update) {
  pbl_irq_lock();
  s_force_update = force_update;
  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_periodic_timer, PBL_MSEC(delay));
  pbl_irq_unlock();
}

void battery_state_force_update(void) {
  // Fire off our periodic timer. Note that we rely on the callback to reschedule the timer
  // for 1 minute intervals rather than create it as a repeating timer. This is because
  // we occasionally want the callback to get triggered immediately
  // (in response to the charging cable being plugged in). In these instances, we reschedule it
  // from the main task.
  prv_schedule_update(0, true);
}

void battery_state_init(void) {
  s_last_battery_state = (BatteryState){.connection = ConnectionStateDischargingUnplugged};
  battery_state_reset_filter();
  battery_state_force_update();

  s_analytics_previous_mv = s_last_battery_state.voltage;
  s_analytics_last_cpct = (s_last_battery_state.percent * 10000U) / PBL_RATIO32_MAX;
}

void battery_state_handle_connection_event(bool is_connected) {
  static const uint32_t RECONNECTION_DELAY_MS = 1000;

  PBL_LOG_VERBOSE("USB Connected:%d", is_connected);

  // Trigger a reset update to the state machine. Delay the update to allow the battery voltage to
  // settle and to debounce reconnection events
  prv_schedule_update(RECONNECTION_DELAY_MS, true);
}

PreciseBatteryChargeState prv_get_precise_charge_state(const BatteryState *state) {
  PreciseBatteryChargeState event_state = {
    .charge_percent = state->percent,
    .pct = pbl_ratio32_to_percent(state->percent),
    .is_charging = (s_last_battery_state.connection == ConnectionStateChargingPlugged),
    .is_plugged = (s_last_battery_state.connection != ConnectionStateDischargingUnplugged)
  };
  return event_state;
}

PBL_SYSCALL(BatteryChargeState, sys_battery_get_charge_state) {
  return battery_get_charge_state();
}

BatteryChargeState battery_get_charge_state(void) {
  bool is_plugged = (s_last_battery_state.connection != ConnectionStateDischargingUnplugged);

#ifdef CONFIG_CHARGER_SIM
  // Read the exact percent the simulator was set to, skipping the lossy voltage-curve roundtrip
  // and the low-power-reserve remap so the watch displays exactly what was requested.
  int32_t percent = PBL_MIN((int32_t)pbl_charger_sim_get_percent(), 100);
  int32_t percent_normalized = percent;
  uint8_t charge_percent = (uint8_t)percent;
#else
  int32_t percent = pbl_ratio32_to_percent(s_last_battery_state.percent);

  // subtract low power reserve, so developer will see 0% when we're approaching low power mode
  int32_t percent_normalized = PBL_MAX((percent - CONFIG_SERVICE_BATTERY_LOW_POWER_PERCENT +
                                        percent / (100 / CONFIG_SERVICE_BATTERY_LOW_POWER_PERCENT)),
                                       0);

  // massage rounding factor so that between 100% to 50% charge the SOC reported is biased to a
  // higher charge percent bin.
  int32_t rounding_factor = 5 + PBL_MAX(((percent - 50) / 10), 0);
  uint8_t charge_percent = PBL_MIN(10 * ((percent_normalized + rounding_factor) / 10), 100);
#endif
  BatteryChargeState state = {
    .charge_percent = charge_percent,
    .is_charging = is_plugged && percent_normalized < 100,
    .is_plugged = is_plugged,
  };
  return state;
}

// For unit tests
struct pbl_delayed_work *battery_state_get_periodic_timer(void) {
  return &s_periodic_timer;
}

uint16_t battery_state_get_voltage(void) {
  return s_last_battery_state.voltage;
}

int32_t battery_state_get_temp(void) {
  return 0;
}

uint32_t battery_state_get_soc_cpct(void) {
  return (uint32_t)(((uint64_t)s_last_battery_state.percent * 10000U) / PBL_RATIO32_MAX);
}

/////////////////
// Analytics

// Note that this is run on a different thread than battery_state!
static void prv_collect_battery(void) {
  int32_t battery_mv = s_last_battery_state.voltage;
  uint32_t battery_soc_cpct = (s_last_battery_state.percent * 10000U) / PBL_RATIO32_MAX;
  int32_t d_mv;
  uint32_t d_soc_cpct;

  d_mv = battery_mv - s_analytics_previous_mv;
  PBL_ANALYTICS_SET_UNSIGNED(battery_voltage, battery_mv);
  PBL_ANALYTICS_SET_SIGNED(battery_voltage_delta, d_mv);
  s_analytics_previous_mv = battery_mv;

  d_soc_cpct = PBL_MAX((int32_t)s_analytics_last_cpct - (int32_t)battery_soc_cpct, 0);
  PBL_ANALYTICS_SET_UNSIGNED(battery_soc_pct, battery_soc_cpct);
  PBL_ANALYTICS_SET_UNSIGNED(battery_soc_pct_drop, d_soc_cpct);
  s_analytics_last_cpct = battery_soc_cpct;
}
PBL_ANALYTICS_COLLECTOR_DEFINE(prv_collect_battery);

#ifdef CONFIG_SHELL
#include <errno.h>

#include <pbl/shell/shell.h>

static int prv_cmd_status(const struct pbl_shell *sh, size_t argc, char **argv) {
  PreciseBatteryChargeState state = prv_get_precise_charge_state(&s_last_battery_state);

  pbl_shell_print(sh, "%" PRIu16 " mV", s_last_battery_state.voltage);
  pbl_shell_print(sh, "batt_percent: %" PRIu32 "%%", pbl_ratio32_to_percent(state.charge_percent));
  pbl_shell_print(sh, "plugged: %s", state.is_plugged ? "YES" : "NO");
  pbl_shell_print(sh, "charging: %s", state.is_charging ? "YES" : "NO");
  return 0;
}

static int prv_cmd_chargeopt(const struct pbl_shell *sh, size_t argc, char **argv) {
  bool is_charging;

  if (!strcmp("disable", argv[1])) {
    is_charging = false;
  } else if (!strcmp("enable", argv[1])) {
    is_charging = true;
  } else {
    pbl_shell_error(sh, "invalid option '%s'", argv[1]);
    return -EINVAL;
  }

  battery_force_charge_enable(is_charging);
  battery_state_force_update();
  return 0;
}

PBL_SHELL_SUBCMD_ADD(sub_battery, status, nullptr, "Print the battery state", prv_cmd_status, 0, 0);
PBL_SHELL_SUBCMD_ADD(sub_battery, chargeopt, nullptr, "Force charging <enable|disable>",
                     prv_cmd_chargeopt, 2, 0);
#endif
#else  // !CONFIG_CHARGER
void battery_state_init(void) {
}

void battery_state_reset_filter(void) {
}

void battery_state_force_update(void) {
}

void battery_state_handle_connection_event(bool is_connected) {
}

PBL_SYSCALL(BatteryChargeState, sys_battery_get_charge_state) {
  return battery_get_charge_state();
}

BatteryChargeState battery_get_charge_state(void) {
  return (BatteryChargeState){
    .charge_percent = 100,
    .is_charging = false,
    .is_plugged = true,
  };
}

uint16_t battery_state_get_voltage(void) {
  return 4200;
}

int32_t battery_state_get_temp(void) {
  return 0;
}

uint32_t battery_state_get_soc_cpct(void) {
  return 10000;
}
#endif // CONFIG_CHARGER
