/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/sensor.h>
#include <pbl/util/size.h>

#include <pbl_test.h>
#include <services/hrm/hrm_agc.h>

#define RATE_HZ       25U
#define FRAME_MS      (1000U / RATE_HZ)
#define FULL_SCALE    8388608.0
#define FULL_SCALE_V  0.9
#define HIGH_GENERAL  ((int32_t)(FULL_SCALE * 0.85))
#define LOW_NA        1000
#define HIGH_NA       3060
#define AMBIENT_PA    0.0
#define PA_PER_AMPERE 1e12

static const int32_t s_gains[] = {
  10000,  25000,   50000,   75000,   100000,  250000,  500000,
  750000, 1000000, 1250000, 1500000, 1750000, 2000000,
};

// A front end: each photodiode sees the LED light times its tissue ratio, in pA per uA
static struct {
  int32_t gain[HRM_AGC_MAX_RX];
  int32_t led_ua;
  double ctr[HRM_AGC_MAX_RX];
  int avail_ret;
  int tia_ret;
  int led_ret;
  int tia_sets;
  int led_sets;
  uint32_t now_ms;
} s_fe;

static struct hrm_ppg_slot_config s_config;
static struct hrm_agc_slot s_agc;

const struct pbl_sensor *const PPG = nullptr;

uint64_t pbl_uptime_ms(void) {
  return s_fe.now_ms;
}

int pbl_sensor_attr_get_avail(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                              enum pbl_sensor_attr attr, struct pbl_sensor_attr_avail *avail) {
  pbl_test_assert_eq(attr, PBL_SENSOR_ATTR_TIA_RESISTANCE);
  if (s_fe.avail_ret != 0) {
    return s_fe.avail_ret;
  }

  *avail = (struct pbl_sensor_attr_avail){
    .kind = PBL_SENSOR_AVAIL_LIST,
    .num = PBL_ARRAY_SIZE(s_gains),
    .vals = s_gains,
  };
  return 0;
}

int pbl_sensor_attr_set(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  size_t gain = 0U;

  pbl_test_assert_eq(spec.type, s_config.type);
  pbl_test_assert_eq(spec.mod, s_config.mod);
  pbl_test_assert(spec.idx < HRM_AGC_MAX_RX);

  switch (attr) {
    case PBL_SENSOR_ATTR_TIA_RESISTANCE:
      if (s_fe.tia_ret != 0) {
        return s_fe.tia_ret;
      }
      while ((gain + 1U) < PBL_ARRAY_SIZE(s_gains) && s_gains[gain + 1U] <= *val) {
        gain++;
      }
      *val = s_gains[gain];
      s_fe.gain[spec.idx] = *val;
      s_fe.tia_sets++;
      return 0;
    case PBL_SENSOR_ATTR_LED_CURRENT:
      if (s_fe.led_ret != 0) {
        return s_fe.led_ret;
      }
      *val = *val < 0 ? 0 : (*val > 200000 ? 200000 : *val);
      s_fe.led_ua = *val;
      s_fe.led_sets++;
      return 0;
    default:
      pbl_test_fail("unexpected attribute %d", attr);
      return -ENOTSUP;
  }
}

// Codes of a 0.9 V full scale converter at the gain of the photodiode
int64_t hrm_ppg_value_to_pa(enum hrm_ppg_role role, uint8_t rx, int32_t value) {
  return (int64_t)(value * FULL_SCALE_V * PA_PER_AMPERE / ((double)s_fe.gain[rx] * FULL_SCALE));
}

static double prv_pa(uint8_t rx) {
  return AMBIENT_PA + s_fe.led_ua * s_fe.ctr[rx];
}

static int32_t prv_code(uint8_t rx) {
  double v = prv_pa(rx) / PA_PER_AMPERE * s_fe.gain[rx];
  double code = v / FULL_SCALE_V * FULL_SCALE;

  return code >= FULL_SCALE ? (int32_t)FULL_SCALE - 1 : (int32_t)code;
}

static void prv_sample(uint8_t rx, int32_t value) {
  hrm_agc_sample(&s_agc, rx, value, s_fe.now_ms);
}

// Feeds the front end's output for @p seconds, following its settings
static void prv_run(uint32_t seconds) {
  for (uint32_t f = 0U; f < seconds * RATE_HZ; f++) {
    s_fe.now_ms += FRAME_MS;
    for (uint8_t rx = 0U; rx < HRM_AGC_MAX_RX; rx++) {
      if ((s_config.rx_mask & (1U << rx)) != 0U) {
        prv_sample(rx, prv_code(rx));
      }
    }
  }
}

static void prv_clear_counts(void) {
  s_fe.tia_sets = 0;
  s_fe.led_sets = 0;
}

PBL_TEST_SETUP(hrm_agc) {
  s_fe = (typeof(s_fe)){.ctr = {100.0, 100.0}, .now_ms = 1000U};
  s_agc = (struct hrm_agc_slot){};
  s_config = (struct hrm_ppg_slot_config){
    .role = HRM_PPG_ROLE_GREEN,
    .type = PBL_SENSOR_INTENSITY,
    .mod = PBL_SENSOR_MOD_LIGHT_GREEN,
    .rx_mask = 0x1U,
    .agc = true,
    .agc_target = HRM_PPG_AGC_GENERAL,
    .initial_ua = 19608U,
    .initial_gain_ohm = 250000U,
    .min_ua = 9412U,
    .max_ua = 149804U,
    .max_gain_ohm = 1000000U,
  };
}

PBL_TEST(hrm_agc, init_applies_the_initial_settings) {
  s_config.rx_mask = 0x3U;
  s_config.initial_gain_ohm = 300000U;

  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);

  pbl_test_assert_eq(s_fe.led_ua, 19608);
  pbl_test_assert_eq(s_agc.led_ua, 19608U);
  // Rounded down to a gain the front end has
  pbl_test_assert_eq(s_fe.gain[0], 250000);
  pbl_test_assert_eq(s_fe.gain[1], 250000);
  pbl_test_assert_eq(s_agc.main_rx, 0U);
  pbl_test_assert_eq(s_agc.gains_ohm[s_agc.max_gain_idx], 1000000);
}

PBL_TEST(hrm_agc, main_photodiode_is_the_first_of_the_mask) {
  s_config.rx_mask = 0x2U;

  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);

  pbl_test_assert_eq(s_agc.main_rx, 1U);
  pbl_test_assert_eq(s_fe.gain[1], 250000);
  pbl_test_assert_eq(s_fe.gain[0], 0);
}

PBL_TEST(hrm_agc, init_fails_with_the_front_end) {
  s_fe.avail_ret = -EIO;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), -EIO);

  s_fe.avail_ret = 0;
  s_fe.tia_ret = -EINVAL;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), -EINVAL);

  s_fe.tia_ret = 0;
  s_fe.led_ret = -EBUSY;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), -EBUSY);
}

PBL_TEST(hrm_agc, signal_in_the_window_is_left_alone) {
  // 1.96 uA of photocurrent, near the ideal level
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);
  prv_clear_counts();

  prv_run(30U);

  pbl_test_assert_eq(s_fe.led_sets, 0);
  pbl_test_assert_eq(s_fe.tia_sets, 0);
  pbl_test_assert_eq(s_fe.led_ua, 19608);
  pbl_test_assert_eq(s_fe.gain[0], 250000);
}

PBL_TEST(hrm_agc, samples_before_settling_are_ignored) {
  s_fe.ctr[0] = 10.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);
  prv_clear_counts();

  // Stamped before the settings were applied
  s_fe.now_ms = 0U;
  for (uint32_t i = 0U; i < 10U * RATE_HZ; i++) {
    hrm_agc_sample(&s_agc, 0U, prv_code(0U), 0U);
  }

  pbl_test_assert_eq(s_fe.led_sets, 0);
}

PBL_TEST(hrm_agc, photodiodes_outside_the_mask_are_ignored) {
  s_fe.ctr[0] = 10.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);
  prv_clear_counts();

  for (uint32_t i = 0U; i < 10U * RATE_HZ; i++) {
    s_fe.now_ms += FRAME_MS;
    prv_sample(1U, 0);
  }

  pbl_test_assert_eq(s_fe.led_sets, 0);
  pbl_test_assert_eq(s_fe.tia_sets, 0);
}

PBL_TEST(hrm_agc, dim_signal_raises_the_led_current) {
  // 588 nA at the initial current: the LED goes to the current giving 2 uA
  s_fe.ctr[0] = 30.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);
  prv_clear_counts();

  prv_run(2U);

  pbl_test_assert_eq(s_fe.led_sets, 1);
  pbl_test_assert_near(s_fe.led_ua, 66667, 100);
  pbl_test_assert_eq(s_fe.gain[0], 250000);
  pbl_test_assert_within((int64_t)(prv_pa(0U) / 1000.0), LOW_NA, HIGH_NA);

  // Then stays there
  prv_clear_counts();
  prv_run(30U);
  pbl_test_assert_eq(s_fe.led_sets, 0);
}

PBL_TEST(hrm_agc, led_current_stops_at_its_limit) {
  // Out of range at any current: 1.5 uA at the highest one
  s_fe.ctr[0] = 10.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);

  prv_run(30U);

  pbl_test_assert_eq(s_fe.led_ua, 149804);
  pbl_test_assert_eq(s_fe.gain[0], 250000);
}

PBL_TEST(hrm_agc, very_dim_signal_raises_the_gain_up_to_its_limit) {
  // 300 nA at the highest current: the gain goes up to the highest allowed
  s_fe.ctr[0] = 2.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);

  prv_run(30U);

  pbl_test_assert_eq(s_fe.led_ua, 149804);
  pbl_test_assert_eq(s_fe.gain[0], 1000000);
}

PBL_TEST(hrm_agc, gain_raise_keeps_headroom) {
  // 1.2 uA at the highest current with the gain at 50 kohm: raised while the level stays below
  // 7/8 of the high level
  s_config.initial_gain_ohm = 50000U;
  s_config.initial_ua = 149804U;
  s_fe.ctr[0] = 8.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);

  prv_run(10U);

  pbl_test_assert(prv_code(0U) < (HIGH_GENERAL + (int32_t)FULL_SCALE) * 7 / 8);
  pbl_test_assert(s_fe.gain[0] > 50000);
  pbl_test_assert(s_fe.gain[0] <= 1000000);
}

PBL_TEST(hrm_agc, saturation_drops_gain_and_current) {
  // Saturated at every setting but the lowest ones
  s_fe.ctr[0] = 1000.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);

  prv_run(1U);
  // Out of range: the current is lowered, but the front end still saturates
  pbl_test_assert(s_fe.led_ua < 19608);
  pbl_test_assert_eq(prv_code(0U), (int32_t)FULL_SCALE - 1);

  prv_run(2U);
  // Two saturated windows in a row: back to the lowest gain and current
  pbl_test_assert_eq(s_fe.led_ua, 9412);
  pbl_test_assert(s_fe.gain[0] < 250000);

  prv_run(30U);
  pbl_test_assert_eq(s_fe.led_ua, 9412);
  pbl_test_assert(prv_code(0U) < HIGH_GENERAL);
}

PBL_TEST(hrm_agc, saturation_at_high_gain_steps_the_gain_down) {
  // At 2 Mohm a saturated sample reads as a dim photocurrent
  s_config.initial_gain_ohm = 2000000U;
  s_config.max_gain_ohm = 2000000U;
  s_fe.ctr[0] = 1000.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);
  prv_clear_counts();

  prv_run(1U);

  pbl_test_assert_eq(s_fe.gain[0], 1750000);
  pbl_test_assert_eq(s_fe.led_ua, 19608);
}

PBL_TEST(hrm_agc, sparse_saturated_samples_mark_the_signal_saturated) {
  // A dim signal at the highest gain with every second sample saturated: saturated samples
  // outweigh the dim level and the gain steps down
  s_config.initial_gain_ohm = 2000000U;
  s_config.max_gain_ohm = 2000000U;
  s_config.initial_ua = 149804U;
  s_fe.ctr[0] = 1.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);
  prv_clear_counts();

  for (uint32_t f = 0U; f < RATE_HZ; f++) {
    s_fe.now_ms += FRAME_MS;
    prv_sample(0U, (f % 2U) ? (int32_t)FULL_SCALE - 1 : prv_code(0U));
  }

  pbl_test_assert_eq(s_fe.gain[0], 1750000);
}

PBL_TEST(hrm_agc, off_center_signal_is_recentered_once_then_rarely) {
  // In range, but stable below 7/8 of the ideal level
  s_fe.ctr[0] = 60.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);
  prv_clear_counts();

  prv_run(1U);
  pbl_test_assert_eq(s_fe.led_sets, 1);

  // The next pass waits for 15 more windows, the first one dropping settling samples
  prv_clear_counts();
  prv_run(14U);
  pbl_test_assert_eq(s_fe.led_sets, 0);
  prv_run(1U);
  pbl_test_assert_eq(s_fe.led_sets, 1);
}

PBL_TEST(hrm_agc, unstable_signal_is_not_recentered) {
  s_fe.ctr[0] = 60.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);
  prv_clear_counts();

  // A pulse of +-15%, but the same mean
  for (uint32_t f = 0U; f < 10U * RATE_HZ; f++) {
    int32_t code = prv_code(0U);
    int32_t swing = (int32_t)((code + FULL_SCALE) * 0.15);

    s_fe.now_ms += FRAME_MS;
    prv_sample(0U, ((f / 4U) % 2U) ? code + swing : code - swing);
  }

  pbl_test_assert_eq(s_fe.led_sets, 0);
}

PBL_TEST(hrm_agc, spo2_target_keeps_a_brighter_signal) {
  // 19.6 uA, too bright for heart rate but right for SpO2
  s_config.agc_target = HRM_PPG_AGC_SPO2;
  s_config.initial_gain_ohm = 25000U;
  s_fe.ctr[0] = 1000.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);
  prv_clear_counts();

  prv_run(30U);

  pbl_test_assert_eq(s_fe.led_sets, 0);

  s_config.agc_target = HRM_PPG_AGC_GENERAL;
  prv_run(2U);
  pbl_test_assert(s_fe.led_sets > 0);
  pbl_test_assert(s_fe.led_ua < 19608);
}

PBL_TEST(hrm_agc, second_photodiode_follows_its_own_level) {
  // The second photodiode sees a quarter of the light of the first
  s_config.rx_mask = 0x3U;
  s_fe.ctr[1] = 25.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);
  prv_clear_counts();

  prv_run(10U);

  pbl_test_assert_eq(s_fe.led_ua, 19608);
  pbl_test_assert_eq(s_fe.gain[0], 250000);
  pbl_test_assert(s_fe.gain[1] > 250000);
  pbl_test_assert(s_fe.gain[1] <= 1000000);
  pbl_test_assert(prv_code(1U) < HIGH_GENERAL);
}

PBL_TEST(hrm_agc, second_photodiode_gain_drops_when_too_bright) {
  s_config.rx_mask = 0x3U;
  s_fe.ctr[1] = 400.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);

  prv_run(10U);

  pbl_test_assert_eq(s_fe.gain[0], 250000);
  pbl_test_assert(s_fe.gain[1] < 250000);
  pbl_test_assert(prv_code(1U) < HIGH_GENERAL);
}

PBL_TEST(hrm_agc, led_change_rescales_the_second_photodiode) {
  // The LED current triples: the second photodiode's gain drops to keep its level
  s_config.rx_mask = 0x3U;
  s_config.initial_gain_ohm = 750000U;
  s_fe.ctr[0] = 10.0;
  s_fe.ctr[1] = 10.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);

  prv_run(1U);

  pbl_test_assert(s_fe.led_ua > 19608);
  pbl_test_assert(s_fe.gain[1] < 750000);
}

PBL_TEST(hrm_agc, update_failure_keeps_running) {
  s_fe.ctr[0] = 30.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);

  s_fe.led_ret = -EIO;
  prv_run(2U);
  pbl_test_assert_eq(s_fe.led_ua, 19608);

  s_fe.led_ret = 0;
  prv_run(2U);
  pbl_test_assert(s_fe.led_ua > 19608);
}

PBL_TEST(hrm_agc, second_photodiode_update_failure_keeps_its_gain) {
  s_config.rx_mask = 0x3U;
  s_fe.ctr[1] = 25.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);

  s_fe.tia_ret = -EIO;
  prv_run(5U);

  pbl_test_assert_eq(s_fe.gain[1], 250000);
  pbl_test_assert_eq(s_agc.gains_ohm[s_agc.gain_idx[1]], 250000);
}

PBL_TEST(hrm_agc, restart_resumes_the_settings) {
  s_fe.ctr[0] = 30.0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);
  prv_run(2U);
  pbl_test_assert(s_fe.led_ua > 19608);

  const int32_t led_ua = s_fe.led_ua;

  s_fe.led_ua = 0;
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);
  pbl_test_assert_eq(s_fe.led_ua, led_ua);

  // Another configuration starts over
  struct hrm_ppg_slot_config other = s_config;

  pbl_test_assert_eq(hrm_agc_init(&s_agc, &other, RATE_HZ), 0);
  pbl_test_assert_eq(s_fe.led_ua, 19608);
}

static void prv_feed_constant(int32_t value, uint32_t frames) {
  for (uint32_t f = 0U; f < frames; f++) {
    s_fe.now_ms += FRAME_MS;
    prv_sample(0U, value);
  }
}

PBL_TEST(hrm_agc, level_below_zero_reads_as_darkness) {
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);

  prv_feed_constant(-1000, RATE_HZ);

  pbl_test_assert_eq(s_fe.led_ua, 149804);
}

PBL_TEST(hrm_agc, level_near_full_scale_is_corrected) {
  // 8.05M codes read as 8.1M once corrected: 3476 nA rather than 3455 nA
  pbl_test_assert_eq(hrm_agc_init(&s_agc, &s_config, RATE_HZ), 0);

  prv_feed_constant(8050000, RATE_HZ);

  pbl_test_assert_near(s_fe.led_ua, 11281, 5);
}
