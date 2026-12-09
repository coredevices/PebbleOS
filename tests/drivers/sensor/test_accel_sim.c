/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/sensor/sim.h>

#include <clar.h>
#include <fake_mutex.h>
#include <fake_rtc.h>
#include <fake_work.h>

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

static int s_samples_delivered;
/* X of the last sample, in um/s2: 1 mg is 9806.65 um/s2. */
static int32_t s_last_x;
static bool s_locked_at_delivery;
static int s_events_delivered;

// The listener may call back into the device, so it must not run under the device lock
static void prv_batch(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch,
                      void *user_data) {
  int32_t um_s2[3];

  cl_assert_equal_i(
      pbl_sensor_decode(sensor, batch, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), 1000000U,
                        pbl_sensor_num_frames(batch, PBL_SENSOR_ACCEL) - 1U, 1U, um_s2),
      3);
  s_last_x = um_s2[0];
  s_samples_delivered += pbl_sensor_num_frames(batch, PBL_SENSOR_ACCEL);
  s_locked_at_delivery = pbl_mutex_is_owner(&sensor->state->lock);
}

static void prv_event(const struct pbl_sensor *sensor, const struct pbl_sensor_event *event,
                      void *user_data) {
  s_events_delivered++;
}

static const struct pbl_sensor_listener s_listener = {.batch = prv_batch, .event = prv_event};

static int prv_set(enum pbl_sensor_attr attr, int32_t val) {
  return pbl_sensor_attr_set(SIM_ACCEL, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), attr, &val);
}

// A sampling interval passes, then the system work queue runs
static void prv_fire(void) {
  fake_work_fire(fake_work_get_next());
  prv_run_work();
}

void test_accel_sim__initialize(void) {
  cl_assert_equal_i(pbl_device_init(&SIM_ACCEL->dev), 0);
  cl_assert_equal_i(pbl_sensor_set_listener(SIM_ACCEL, &s_listener), 0);
  cl_assert_equal_i(prv_set(PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, 25000), 0);
  s_samples_delivered = 0;
  s_last_x = 0;
  s_locked_at_delivery = true;
  s_events_delivered = 0;
}

void test_accel_sim__cleanup(void) {
  pbl_accel_sim_flush(SIM_ACCEL);
  (void)prv_set(PBL_SENSOR_ATTR_REPORT_LATENCY, PBL_SENSOR_LATENCY_NONE);
  (void)pbl_sensor_set_event(SIM_ACCEL, PBL_SENSOR_EVENT_SHAKE, false);
  (void)pbl_sensor_set_listener(SIM_ACCEL, nullptr);
  // Takes back what a test left queued
  prv_run_work();
  fake_mutex_reset(true /* assert_all_unlocked */);
  fake_work_cleanup();
}

void test_accel_sim__sample_is_delivered_without_the_device_lock(void) {
  cl_assert_equal_i(prv_set(PBL_SENSOR_ATTR_REPORT_LATENCY, 1000000), 0);

  fake_work_fire(fake_work_get_next());
  cl_assert_equal_i(s_samples_delivered, 0);

  prv_run_work();
  cl_assert_equal_i(s_samples_delivered, 1);
  cl_assert(!s_locked_at_delivery);
}

void test_accel_sim__report_latency_is_none_or_every_frame(void) {
  int32_t latency_us = 1000000;

  cl_assert_equal_i(pbl_sensor_attr_set(SIM_ACCEL, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL),
                                        PBL_SENSOR_ATTR_REPORT_LATENCY, &latency_us),
                    0);
  cl_assert_equal_i(latency_us, 0);

  cl_assert_equal_i(prv_set(PBL_SENSOR_ATTR_REPORT_LATENCY, PBL_SENSOR_LATENCY_NONE), 0);
  cl_assert_equal_i(pbl_sensor_attr_get(SIM_ACCEL, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL),
                                        PBL_SENSOR_ATTR_REPORT_LATENCY, &latency_us),
                    0);
  cl_assert_equal_i(latency_us, PBL_SENSOR_LATENCY_NONE);
}

void test_accel_sim__fed_samples_replay_in_order(void) {
  const struct pbl_accel_sim_sample samples[] = {{.x = 1}, {.x = 2}};

  cl_assert_equal_i(prv_set(PBL_SENSOR_ATTR_REPORT_LATENCY, 0), 0);
  cl_assert_equal_i(pbl_accel_sim_feed(SIM_ACCEL, samples, 2), 2);

  prv_fire();
  cl_assert_equal_i(s_last_x, 9807);
  prv_fire();
  cl_assert_equal_i(s_last_x, 19613);
  prv_fire();
  cl_assert_equal_i(s_last_x, 19613);
  cl_assert_equal_i(s_samples_delivered, 3);
}

void test_accel_sim__feed_latches_without_subscriber(void) {
  const struct pbl_accel_sim_sample sample = {.x = 7};
  int32_t um_s2[3];

  cl_assert_equal_i(pbl_accel_sim_feed(SIM_ACCEL, &sample, 1), 1);
  prv_fire();

  cl_assert_equal_p(fake_work_get_next(), nullptr);
  cl_assert_equal_i(
      pbl_sensor_read(SIM_ACCEL, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), 1000000U, um_s2, nullptr), 0);
  cl_assert_equal_i(um_s2[0], 68647);
  cl_assert_equal_i(s_samples_delivered, 0);
}

void test_accel_sim__feed_drops_what_does_not_fit(void) {
  static struct pbl_accel_sim_sample samples[PBL_ACCEL_SIM_QUEUE_SIZE + 1U];

  cl_assert_equal_i(pbl_accel_sim_feed(SIM_ACCEL, samples, PBL_ACCEL_SIM_QUEUE_SIZE + 1U),
                    PBL_ACCEL_SIM_QUEUE_SIZE);
  cl_assert_equal_i(pbl_accel_sim_feed(SIM_ACCEL, samples, 1), 0);
}

void test_accel_sim__flush_drops_queued_samples(void) {
  const struct pbl_accel_sim_sample samples[] = {{.x = 1}, {.x = 2}};
  const struct pbl_accel_sim_sample sample = {.x = 3};

  cl_assert_equal_i(prv_set(PBL_SENSOR_ATTR_REPORT_LATENCY, 0), 0);
  cl_assert_equal_i(pbl_accel_sim_feed(SIM_ACCEL, samples, 2), 2);
  prv_fire();

  pbl_accel_sim_flush(SIM_ACCEL);
  cl_assert_equal_i(pbl_accel_sim_feed(SIM_ACCEL, &sample, 1), 1);
  prv_fire();

  cl_assert_equal_i(s_last_x, 29420);
}

void test_accel_sim__event_needs_detection(void) {
  const struct pbl_sensor_event event = {
    .type = PBL_SENSOR_EVENT_SHAKE,
    .mod = PBL_SENSOR_MOD_Z,
    .direction = 1,
  };

  pbl_accel_sim_report_event(SIM_ACCEL, &event);
  prv_run_work();
  cl_assert_equal_i(s_events_delivered, 0);

  cl_assert_equal_i(pbl_sensor_set_event(SIM_ACCEL, PBL_SENSOR_EVENT_SHAKE, true), 0);
  pbl_accel_sim_report_event(SIM_ACCEL, &event);
  prv_run_work();
  cl_assert_equal_i(s_events_delivered, 1);
}

void test_accel_sim__no_sampling_frequency_stops_the_batches(void) {
  cl_assert_equal_i(prv_set(PBL_SENSOR_ATTR_REPORT_LATENCY, 0), 0);
  prv_fire();
  cl_assert_equal_i(s_samples_delivered, 1);

  cl_assert_equal_i(prv_set(PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, 0), 0);
  cl_assert_equal_p(fake_work_get_next(), nullptr);

  cl_assert_equal_i(prv_set(PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, 25000), 0);
  prv_fire();
  cl_assert_equal_i(s_samples_delivered, 2);
}

void test_accel_sim__sampling_frequency_saturates(void) {
  int32_t mhz = 5000000;

  cl_assert_equal_i(pbl_sensor_attr_set(SIM_ACCEL, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL),
                                        PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, &mhz),
                    0);
  cl_assert_equal_i(mhz, 1000000);
}
