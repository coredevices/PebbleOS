/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>

// The parts of the nRF Fuel Gauge library interface the battery state service uses, for a test
// fake to implement.

struct battery_model {
  float capacity;
};

extern const size_t nrf_fuel_gauge_state_size;

struct nrf_fuel_gauge_runtime_parameters {
  float a;
  float b;
  float c;
  float d;
  bool discard_positive_deltaz;
};

struct nrf_fuel_gauge_init_parameters {
  float v0;
  float i0;
  float t0;
  const struct battery_model *model;
  const void *state;
};

enum nrf_fuel_gauge_charge_state {
  NRF_FUEL_GAUGE_CHARGE_STATE_IDLE,
  NRF_FUEL_GAUGE_CHARGE_STATE_TRICKLE,
  NRF_FUEL_GAUGE_CHARGE_STATE_CC,
  NRF_FUEL_GAUGE_CHARGE_STATE_CC_VBUS_LIMITED,
  NRF_FUEL_GAUGE_CHARGE_STATE_CV,
  NRF_FUEL_GAUGE_CHARGE_STATE_COMPLETE,
};

enum nrf_fuel_gauge_ext_state_info_type {
  NRF_FUEL_GAUGE_EXT_STATE_INFO_VBUS_CONNECTED,
  NRF_FUEL_GAUGE_EXT_STATE_INFO_VBUS_DISCONNECTED,
  NRF_FUEL_GAUGE_EXT_STATE_INFO_CHARGE_STATE_CHANGE,
  NRF_FUEL_GAUGE_EXT_STATE_INFO_CHARGE_CURRENT_CORRECTION,
  NRF_FUEL_GAUGE_EXT_STATE_INFO_DISCHARGE_CURRENT_CORRECTION,
  NRF_FUEL_GAUGE_EXT_STATE_INFO_CHARGE_CURRENT_LIMIT,
  NRF_FUEL_GAUGE_EXT_STATE_INFO_TERM_CURRENT,
};

union nrf_fuel_gauge_ext_state_info_data {
  enum nrf_fuel_gauge_charge_state charge_state;
  float charge_current_limit;
  float charge_term_current;
};

int nrf_fuel_gauge_init(const struct nrf_fuel_gauge_init_parameters *parameters, float *v0);
struct nrf_fuel_gauge_state_info;

float nrf_fuel_gauge_process(float v, float i, float T, float t_delta,
                             struct nrf_fuel_gauge_state_info *state);
float nrf_fuel_gauge_tte_get(void);
float nrf_fuel_gauge_ttf_get(void);
void nrf_fuel_gauge_idle_set(float v, float T, float i_avg);
int nrf_fuel_gauge_state_get(void *state, size_t size);
int nrf_fuel_gauge_ext_state_update(enum nrf_fuel_gauge_ext_state_info_type type,
                                    union nrf_fuel_gauge_ext_state_info_data *data);
void nrf_fuel_gauge_param_adjust(const struct nrf_fuel_gauge_runtime_parameters *params);
