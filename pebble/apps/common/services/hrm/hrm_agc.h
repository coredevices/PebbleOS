/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/sensor.h>

#include <pebble/services/hrm/hrm_ppg.h>

#define HRM_AGC_MAX_RX 2

/* Front end channels serving a role, and how far AGC may drive them. */
struct hrm_ppg_slot_config {
  /** Role. */
  enum hrm_ppg_role role;
  /** Channel type, an enum pbl_sensor_type. */
  uint8_t type;
  /** Channel modifier, an enum pbl_sensor_mod. */
  uint8_t mod;
  /** Photodiodes, channel indices; with AGC, the first one drives the LED current and the others
   * follow in gain. */
  uint8_t rx_mask;
  /** Run AGC on the channels. */
  bool agc;
  /** AGC target window. */
  enum hrm_ppg_agc_target agc_target;
  /** LED current at the first start, in microamperes. */
  uint32_t initial_ua;
  /** Receiver gain at the first start, in ohms. */
  uint32_t initial_gain_ohm;
  /** Lowest LED current the AGC may set, in microamperes. */
  uint32_t min_ua;
  /** Highest LED current the AGC may set, in microamperes. */
  uint32_t max_ua;
  /** Highest receiver gain the AGC may set, in ohms. */
  uint32_t max_gain_ohm;
};

struct hrm_agc_window {
  uint32_t count;
  uint32_t drop;
  int64_t sum;
  int32_t max;
  int32_t min;
  int32_t history[2];
  uint8_t history_len;
};

struct hrm_agc_slot {
  const struct hrm_ppg_slot_config *config;
  const int32_t *gains_ohm;
  uint8_t num_gains;
  uint16_t rate_hz;
  uint8_t main_rx;
  uint32_t led_ua;
  uint8_t gain_idx[HRM_AGC_MAX_RX];
  uint8_t max_gain_idx;
  struct hrm_agc_window window[HRM_AGC_MAX_RX];
  bool adjusted;
  uint32_t settle_ms;
  bool recentered;
  uint8_t recenter_count;
  uint32_t sat_count;
  uint32_t sat_samples;
  bool saturated;
  bool prev_mean_valid;
  int32_t prev_mean;
};

/* The channel of photodiode @p rx of a role. */
static inline struct pbl_sensor_chan_spec hrm_agc_spec(const struct hrm_ppg_slot_config *config,
                                                       uint8_t rx) {
  return PBL_SENSOR_SPEC(config->type, config->mod, rx);
}

int hrm_agc_init(struct hrm_agc_slot *agc, const struct hrm_ppg_slot_config *config,
                 uint16_t rate_hz);

void hrm_agc_sample(struct hrm_agc_slot *agc, uint8_t rx, int32_t value, uint32_t time_ms);
