/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/sensor/sim.h>

#include <fake_mutex.h>
#include <fake_rtc.h>
#include <fake_work.h>
#include <pbl_test.h>

#define GREEN   PBL_SENSOR_SPEC(PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_GREEN)
#define AMBIENT PBL_SENSOR_SPEC(PBL_SENSOR_INTENSITY)
#define NANO    1000000000U

static struct pbl_work *s_work;

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  bool queued = s_work == nullptr;

  s_work = work;
  return queued;
}

// A report latency passes, then the system work queue runs
static void prv_fire(void) {
  struct pbl_work *work;

  fake_work_fire(fake_work_get_next());
  work = s_work;
  s_work = nullptr;
  if (work != nullptr) {
    work->fn(work);
  }
}

static int s_batches;
static uint8_t s_num_chans;
static uint16_t s_frames;
static int32_t s_raw;
static int32_t s_na;

static void prv_batch(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch,
                      void *user_data) {
  s_batches++;
  s_num_chans = batch->num_chans;
  s_frames = pbl_sensor_num_frames(batch, PBL_SENSOR_INTENSITY);
  s_raw = 0;
  s_na = 0;

  if (pbl_sensor_decode_raw(batch, GREEN, 0U, 1U, &s_raw) == 1) {
    pbl_test_assert_eq(pbl_sensor_decode(sensor, batch, GREEN, NANO, 0U, 1U, &s_na), 1);
  }
}

static const struct pbl_sensor_listener s_listener = {.batch = prv_batch};

static int prv_set(struct pbl_sensor_chan_spec spec, enum pbl_sensor_attr attr, int32_t val) {
  int ret = pbl_sensor_attr_set(SIM_PPG, spec, attr, &val);

  return (ret == 0) ? val : ret;
}

PBL_TEST_SETUP(ppg_sim) {
  pbl_test_assert_eq(pbl_device_init(&SIM_PPG->dev), 0);
  pbl_test_assert_eq(pbl_sensor_set_listener(SIM_PPG, &s_listener), 0);
  pbl_test_assert_eq(prv_set(GREEN, PBL_SENSOR_ATTR_ENABLE, 1), 1);
  pbl_test_assert_eq(prv_set(AMBIENT, PBL_SENSOR_ATTR_ENABLE, 1), 1);
  pbl_test_assert_eq(prv_set(GREEN, PBL_SENSOR_ATTR_TIA_RESISTANCE, 100000), 100000);
  pbl_test_assert_eq(prv_set(GREEN, PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, 25000), 25000);
  pbl_test_assert_eq(prv_set(GREEN, PBL_SENSOR_ATTR_REPORT_LATENCY, 0), 40000);
  pbl_ppg_sim_set_pulse(SIM_PPG, 60U, 0U);
  s_batches = 0;
}

PBL_TEST_TEARDOWN(ppg_sim) {
  (void)prv_set(GREEN, PBL_SENSOR_ATTR_REPORT_LATENCY, PBL_SENSOR_LATENCY_NONE);
  (void)pbl_sensor_set_listener(SIM_PPG, nullptr);
}

PBL_TEST(ppg_sim, reports_batches_of_the_latency) {
  pbl_test_assert_eq(prv_set(GREEN, PBL_SENSOR_ATTR_REPORT_LATENCY, 400000), 400000);

  prv_fire();

  pbl_test_assert_eq(s_batches, 1);
  pbl_test_assert_eq(s_frames, 10);
  pbl_test_assert_eq(s_num_chans, 4);
  pbl_test_assert(s_raw > 0);
}

PBL_TEST(ppg_sim, disabled_channels_leave_the_frames) {
  pbl_test_assert_eq(prv_set(GREEN, PBL_SENSOR_ATTR_ENABLE, 0), 0);

  prv_fire();

  pbl_test_assert_eq(s_num_chans, 3);
  pbl_test_assert_eq(s_raw, 0);
}

PBL_TEST(ppg_sim, scale_follows_the_gain) {
  int32_t raw;
  int32_t na;

  prv_fire();
  raw = s_raw;
  na = s_na;

  pbl_test_assert_eq(prv_set(GREEN, PBL_SENSOR_ATTR_TIA_RESISTANCE, 250000), 250000);
  prv_fire();

  pbl_test_assert(s_raw > 2 * raw);
  pbl_test_assert(s_na >= na - 1 && s_na <= na + 1);
}

PBL_TEST(ppg_sim, scale_is_exact_at_every_gain) {
  static const int32_t gains[] = {10000, 25000, 50000, 75000, 100000};
  int32_t na;

  prv_fire();
  na = s_na;

  for (size_t i = 0U; i < sizeof(gains) / sizeof(gains[0]); i++) {
    pbl_test_assert_eq(prv_set(GREEN, PBL_SENSOR_ATTR_TIA_RESISTANCE, gains[i]), gains[i]);
    prv_fire();

    pbl_test_assert(s_na >= na - 1 && s_na <= na + 1);
  }
}

PBL_TEST(ppg_sim, gains_round_down) {
  struct pbl_sensor_attr_avail avail;

  pbl_test_assert_eq(prv_set(GREEN, PBL_SENSOR_ATTR_TIA_RESISTANCE, 299999), 250000);
  pbl_test_assert_eq(prv_set(GREEN, PBL_SENSOR_ATTR_TIA_RESISTANCE, 1), 10000);
  pbl_test_assert_eq(
      pbl_sensor_attr_get_avail(SIM_PPG, GREEN, PBL_SENSOR_ATTR_TIA_RESISTANCE, &avail), 0);
  pbl_test_assert_eq(avail.kind, PBL_SENSOR_AVAIL_LIST);
}

PBL_TEST(ppg_sim, ambient_has_no_led) {
  pbl_test_assert_eq(prv_set(GREEN, PBL_SENSOR_ATTR_LED_CURRENT, 30000), 30000);
  pbl_test_assert_eq(prv_set(AMBIENT, PBL_SENSOR_ATTR_LED_CURRENT, 30000), -ENOTSUP);
}

PBL_TEST(ppg_sim, led_current_raises_the_light) {
  int32_t na;

  pbl_test_assert_eq(prv_set(GREEN, PBL_SENSOR_ATTR_LED_CURRENT, 10000), 10000);
  prv_fire();
  na = s_na;

  pbl_test_assert_eq(prv_set(GREEN, PBL_SENSOR_ATTR_LED_CURRENT, 40000), 40000);
  prv_fire();

  pbl_test_assert(s_na > na);
}
