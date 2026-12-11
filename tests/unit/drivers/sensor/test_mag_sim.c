/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/sensor/sim.h>

#include <fake_mutex.h>
#include <fake_rtc.h>
#include <fake_work.h>
#include <pbl_test.h>

static struct pbl_work *s_work;

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  bool queued = s_work == nullptr;

  s_work = work;
  return queued;
}

// Runs what the class deferred to the system work queue
static void prv_run_work(void) {
  struct pbl_work *work = s_work;

  s_work = nullptr;
  if (work != nullptr) {
    work->fn(work);
  }
}

// A sampling interval passes, then the system work queue runs
static void prv_fire(void) {
  fake_work_fire(fake_work_get_next());
  prv_run_work();
}

static int s_samples;
static int32_t s_last[3];

static void prv_batch(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch,
                      void *user_data) {
  uint16_t frames = pbl_sensor_num_frames(batch, PBL_SENSOR_MAGN);

  s_samples += frames;
  pbl_test_assert_eq(pbl_sensor_decode(sensor, batch, PBL_SENSOR_SPEC(PBL_SENSOR_MAGN), 1000000000U,
                                       frames - 1U, 1U, s_last),
                     3);
}

static const struct pbl_sensor_listener s_listener = {.batch = prv_batch};

static int prv_set_latency(int32_t latency_us) {
  return pbl_sensor_attr_set(SIM_MAG, PBL_SENSOR_SPEC(PBL_SENSOR_MAGN),
                             PBL_SENSOR_ATTR_REPORT_LATENCY, &latency_us);
}

static int prv_set_frequency(int32_t mhz) {
  return pbl_sensor_attr_set(SIM_MAG, PBL_SENSOR_SPEC(PBL_SENSOR_MAGN),
                             PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, &mhz);
}

PBL_TEST_SETUP(mag_sim) {
  pbl_test_assert_eq(pbl_device_init(&SIM_MAG->dev), 0);
  pbl_test_assert_eq(pbl_sensor_set_listener(SIM_MAG, &s_listener), 0);
  pbl_test_assert_eq(prv_set_latency(0), 0);
  s_samples = 0;
  s_last[0] = s_last[1] = s_last[2] = 0;
}

PBL_TEST_TEARDOWN(mag_sim) {
  (void)prv_set_frequency(0);
  (void)prv_set_latency(PBL_SENSOR_LATENCY_NONE);
  pbl_mag_sim_set(SIM_MAG, 0, 0, 0);
  (void)pbl_sensor_set_listener(SIM_MAG, nullptr);
  // Takes back what a test left queued
  prv_run_work();
  fake_mutex_reset(true /* assert_all_unlocked */);
  fake_work_cleanup();
}

PBL_TEST(mag_sim, reports_the_set_field_while_sampling) {
  pbl_test_assert_eq(prv_set_frequency(10000), 0);
  pbl_mag_sim_set(SIM_MAG, 10000, -20000, 30000);

  prv_fire();
  prv_fire();

  pbl_test_assert_eq(s_samples, 2);
  pbl_test_assert_eq(s_last[0], 10000);
  pbl_test_assert_eq(s_last[1], -20000);
  pbl_test_assert_eq(s_last[2], 30000);
}

PBL_TEST(mag_sim, reports_nothing_without_a_latency) {
  pbl_test_assert_eq(prv_set_latency(PBL_SENSOR_LATENCY_NONE), 0);
  pbl_test_assert_eq(prv_set_frequency(10000), 0);
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);

  pbl_test_assert_eq(prv_set_latency(0), 0);
  prv_fire();
  pbl_test_assert_eq(s_samples, 1);
}

PBL_TEST(mag_sim, reports_every_frame_whatever_the_latency) {
  int32_t latency_us = 500000;

  pbl_test_assert_eq(pbl_sensor_attr_set(SIM_MAG, PBL_SENSOR_SPEC(PBL_SENSOR_MAGN),
                                         PBL_SENSOR_ATTR_REPORT_LATENCY, &latency_us),
                     0);
  pbl_test_assert_eq(latency_us, 0);
}

PBL_TEST(mag_sim, stops_when_sampling_stops) {
  int32_t mhz;

  pbl_test_assert_eq(prv_set_frequency(10000), 0);
  pbl_test_assert_eq(prv_set_frequency(0), 0);

  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
  pbl_test_assert_eq(pbl_sensor_attr_get(SIM_MAG, PBL_SENSOR_SPEC(PBL_SENSOR_MAGN),
                                         PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, &mhz),
                     0);
  pbl_test_assert_eq(mhz, 0);
}

PBL_TEST(mag_sim, read_measures_the_field) {
  int32_t nt[3];

  pbl_mag_sim_set(SIM_MAG, 4200, 0, -100);

  pbl_test_assert_eq(
      pbl_sensor_read(SIM_MAG, PBL_SENSOR_SPEC(PBL_SENSOR_MAGN), 1000000000U, nt, nullptr), 0);
  pbl_test_assert_eq(nt[0], 4200);
  pbl_test_assert_eq(nt[2], -100);
}
