/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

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

static int s_samples_delivered;
/* X of the last sample, in um/s2: 1 mg is 9806.65 um/s2. */
static int32_t s_last_x;
static bool s_locked_at_delivery;
static int s_events_delivered;

// The listener may call back into the device, so it must not run under the device lock
static void prv_batch(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch,
                      void *user_data) {
  int32_t um_s2[3];

  pbl_test_assert_eq(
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

PBL_TEST_SETUP(accel_sim) {
  pbl_test_assert_eq(pbl_device_init(&SIM_ACCEL->dev), 0);
  pbl_test_assert_eq(pbl_sensor_set_listener(SIM_ACCEL, &s_listener), 0);
  pbl_test_assert_eq(prv_set(PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, 25000), 0);
  s_samples_delivered = 0;
  s_last_x = 0;
  s_locked_at_delivery = true;
  s_events_delivered = 0;
}

PBL_TEST_TEARDOWN(accel_sim) {
  pbl_accel_sim_flush(SIM_ACCEL);
  (void)prv_set(PBL_SENSOR_ATTR_REPORT_LATENCY, PBL_SENSOR_LATENCY_NONE);
  (void)pbl_sensor_set_event(SIM_ACCEL, PBL_SENSOR_EVENT_SHAKE, false);
  (void)pbl_sensor_set_listener(SIM_ACCEL, nullptr);
  // Takes back what a test left queued
  prv_run_work();
  fake_mutex_reset(true /* assert_all_unlocked */);
  fake_work_cleanup();
}

PBL_TEST(accel_sim, sample_is_delivered_without_the_device_lock) {
  pbl_test_assert_eq(prv_set(PBL_SENSOR_ATTR_REPORT_LATENCY, 1000000), 0);

  fake_work_fire(fake_work_get_next());
  pbl_test_assert_eq(s_samples_delivered, 0);

  prv_run_work();
  pbl_test_assert_eq(s_samples_delivered, 1);
  pbl_test_assert(!s_locked_at_delivery);
}

PBL_TEST(accel_sim, report_latency_is_none_or_every_frame) {
  int32_t latency_us = 1000000;

  pbl_test_assert_eq(pbl_sensor_attr_set(SIM_ACCEL, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL),
                                         PBL_SENSOR_ATTR_REPORT_LATENCY, &latency_us),
                     0);
  pbl_test_assert_eq(latency_us, 0);

  pbl_test_assert_eq(prv_set(PBL_SENSOR_ATTR_REPORT_LATENCY, PBL_SENSOR_LATENCY_NONE), 0);
  pbl_test_assert_eq(pbl_sensor_attr_get(SIM_ACCEL, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL),
                                         PBL_SENSOR_ATTR_REPORT_LATENCY, &latency_us),
                     0);
  pbl_test_assert_eq(latency_us, PBL_SENSOR_LATENCY_NONE);
}

PBL_TEST(accel_sim, fed_samples_replay_in_order) {
  const struct pbl_accel_sim_sample samples[] = {{.x = 1}, {.x = 2}};

  pbl_test_assert_eq(prv_set(PBL_SENSOR_ATTR_REPORT_LATENCY, 0), 0);
  pbl_test_assert_eq(pbl_accel_sim_feed(SIM_ACCEL, samples, 2), 2);

  prv_fire();
  pbl_test_assert_eq(s_last_x, 9807);
  prv_fire();
  pbl_test_assert_eq(s_last_x, 19613);
  prv_fire();
  pbl_test_assert_eq(s_last_x, 19613);
  pbl_test_assert_eq(s_samples_delivered, 3);
}

PBL_TEST(accel_sim, feed_latches_without_subscriber) {
  const struct pbl_accel_sim_sample sample = {.x = 7};
  int32_t um_s2[3];

  pbl_test_assert_eq(pbl_accel_sim_feed(SIM_ACCEL, &sample, 1), 1);
  prv_fire();

  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);
  pbl_test_assert_eq(
      pbl_sensor_read(SIM_ACCEL, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), 1000000U, um_s2, nullptr), 0);
  pbl_test_assert_eq(um_s2[0], 68647);
  pbl_test_assert_eq(s_samples_delivered, 0);
}

PBL_TEST(accel_sim, feed_drops_what_does_not_fit) {
  static struct pbl_accel_sim_sample samples[PBL_ACCEL_SIM_QUEUE_SIZE + 1U];

  pbl_test_assert_eq(pbl_accel_sim_feed(SIM_ACCEL, samples, PBL_ACCEL_SIM_QUEUE_SIZE + 1U),
                     PBL_ACCEL_SIM_QUEUE_SIZE);
  pbl_test_assert_eq(pbl_accel_sim_feed(SIM_ACCEL, samples, 1), 0);
}

PBL_TEST(accel_sim, flush_drops_queued_samples) {
  const struct pbl_accel_sim_sample samples[] = {{.x = 1}, {.x = 2}};
  const struct pbl_accel_sim_sample sample = {.x = 3};

  pbl_test_assert_eq(prv_set(PBL_SENSOR_ATTR_REPORT_LATENCY, 0), 0);
  pbl_test_assert_eq(pbl_accel_sim_feed(SIM_ACCEL, samples, 2), 2);
  prv_fire();

  pbl_accel_sim_flush(SIM_ACCEL);
  pbl_test_assert_eq(pbl_accel_sim_feed(SIM_ACCEL, &sample, 1), 1);
  prv_fire();

  pbl_test_assert_eq(s_last_x, 29420);
}

PBL_TEST(accel_sim, event_needs_detection) {
  const struct pbl_sensor_event event = {
    .type = PBL_SENSOR_EVENT_SHAKE,
    .mod = PBL_SENSOR_MOD_Z,
    .direction = 1,
  };

  pbl_accel_sim_report_event(SIM_ACCEL, &event);
  prv_run_work();
  pbl_test_assert_eq(s_events_delivered, 0);

  pbl_test_assert_eq(pbl_sensor_set_event(SIM_ACCEL, PBL_SENSOR_EVENT_SHAKE, true), 0);
  pbl_accel_sim_report_event(SIM_ACCEL, &event);
  prv_run_work();
  pbl_test_assert_eq(s_events_delivered, 1);
}

PBL_TEST(accel_sim, no_sampling_frequency_stops_the_batches) {
  pbl_test_assert_eq(prv_set(PBL_SENSOR_ATTR_REPORT_LATENCY, 0), 0);
  prv_fire();
  pbl_test_assert_eq(s_samples_delivered, 1);

  pbl_test_assert_eq(prv_set(PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, 0), 0);
  pbl_test_assert_ptr_eq(fake_work_get_next(), nullptr);

  pbl_test_assert_eq(prv_set(PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, 25000), 0);
  prv_fire();
  pbl_test_assert_eq(s_samples_delivered, 2);
}

PBL_TEST(accel_sim, sampling_frequency_saturates) {
  int32_t mhz = 5000000;

  pbl_test_assert_eq(pbl_sensor_attr_set(SIM_ACCEL, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL),
                                         PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, &mhz),
                     0);
  pbl_test_assert_eq(mhz, 1000000);
}
