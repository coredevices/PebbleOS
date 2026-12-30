/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/power/charger.h>

#include <pbl_test.h>

// A charger whose measurements and state the test sets.

static struct {
  bool online;
  bool charging;
  enum pbl_charger_status status;
  struct pbl_charger_measurements meas;
  int meas_ret;
  int status_ret;
  bool enabled;
  int enable_calls;
  struct pbl_charger_listener *listener;
} s_charger;

const struct pbl_charger *const CHARGER = (const struct pbl_charger *)&s_charger;

int pbl_charger_is_online(const struct pbl_charger *charger, bool *online) {
  pbl_test_assert(charger == CHARGER);
  *online = s_charger.online;
  return 0;
}

int pbl_charger_get_status(const struct pbl_charger *charger, enum pbl_charger_status *status) {
  if (s_charger.status_ret != 0) {
    return s_charger.status_ret;
  }
  *status = s_charger.status;
  return 0;
}

int pbl_charger_is_charging(const struct pbl_charger *charger, bool *charging) {
  *charging = s_charger.charging;
  return 0;
}

int pbl_charger_get_measurements(const struct pbl_charger *charger,
                                 struct pbl_charger_measurements *meas) {
  if (s_charger.meas_ret != 0) {
    return s_charger.meas_ret;
  }
  *meas = s_charger.meas;
  return 0;
}

int pbl_charger_enable(const struct pbl_charger *charger, bool enable) {
  s_charger.enabled = enable;
  s_charger.enable_calls++;
  return 0;
}

void pbl_charger_add_listener(const struct pbl_charger *charger,
                              struct pbl_charger_listener *listener) {
  s_charger.listener = listener;
}

//! Plugs or unplugs the charger, telling its listener.
static inline void fake_charger_set_online(bool online) {
  s_charger.online = online;
  if (s_charger.listener != nullptr) {
    s_charger.listener->online_changed(CHARGER, s_charger.listener);
  }
}

//! Resets the charger: unplugged, 3.85 V at rest and 25 C.
static inline void fake_charger_reset(void) {
  struct pbl_charger_listener *listener = s_charger.listener;

  s_charger = (typeof(s_charger)){
    .status = PBL_CHARGER_STATUS_UNKNOWN,
    .meas = {.voltage_mv = 3850, .current_ua = 0, .temp_mc = 25000},
    .listener = listener,
  };
}
