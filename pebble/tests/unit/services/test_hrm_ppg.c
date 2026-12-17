/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/sensor/sim.h>
#include <pbl/util/size.h>

#include <fake_mutex.h>
#include <fake_pbl_malloc.h>
#include <fake_sys_work.h>
#include <fake_work.h>
#include <pbl_test.h>
#include <pebble/services/hrm/hrm_ppg.h>

#define GREEN      PBL_SENSOR_SPEC(PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_GREEN)
#define RED        PBL_SENSOR_SPEC(PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_RED)
#define MAX_FRAMES 1024U

const struct pbl_sensor *const PPG = SIM_PPG;

static uint64_t s_now_us;

uint64_t pbl_uptime_us(void) {
  return s_now_us;
}

uint64_t pbl_uptime_ms(void) {
  return s_now_us / 1000U;
}

// Work items the sensor core submits, run when the test says so
static struct pbl_work *s_work;

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  bool queued = s_work == nullptr;

  s_work = work;
  return queued;
}

// ---- spy backend -------------------------------------------------------------

static struct {
  int start_ret;
  int starts;
  int stops;
  struct hrm_ppg_session session;
  struct hrm_ppg_frame frames[MAX_FRAMES];
  uint32_t num_frames;
  HRMActivityScene scene;
  int scenes;
} s_backend;

static int prv_start(const struct hrm_ppg_session *session) {
  s_backend.starts++;
  s_backend.session = *session;
  return s_backend.start_ret;
}

static void prv_stop(void) {
  s_backend.stops++;
}

static void prv_process(const struct hrm_ppg_frame *frame) {
  if (s_backend.num_frames < MAX_FRAMES) {
    s_backend.frames[s_backend.num_frames] = *frame;
  }
  s_backend.num_frames++;
}

static void prv_set_scene(HRMActivityScene scene) {
  s_backend.scene = scene;
  s_backend.scenes++;
}

const struct hrm_ppg_backend HRM_PPG_BACKEND = {
  .start = prv_start,
  .stop = prv_stop,
  .process = prv_process,
  .set_scene = prv_set_scene,
};

// ---- manager -----------------------------------------------------------------

#define MAX_DATA 16

static HRMData s_data[MAX_DATA];
static int s_num_data;
static HRMAccelData s_accel;
static int s_accel_releases;

void hrm_manager_new_data_cb(const HRMData *data) {
  pbl_test_assert(s_num_data < MAX_DATA);
  s_data[s_num_data++] = *data;
}

HRMAccelData *hrm_manager_get_accel_data(void) {
  return &s_accel;
}

void hrm_manager_release_accel_data(void) {
  s_accel.num_samples = 0U;
  s_accel_releases++;
}

// ---- helpers -----------------------------------------------------------------

// The sampling timer of the front end fires: it reports a batch to the listener
static void prv_batch(void) {
  struct pbl_delayed_work *timer = fake_work_get_next();
  struct pbl_work *work;

  pbl_test_assert(timer != nullptr);
  s_now_us += (uint64_t)fake_work_timeout_ms(timer) * 1000U;
  fake_work_fire(timer);
  work = s_work;
  s_work = nullptr;
  if (work != nullptr) {
    work->fn(work);
  }
}

static void prv_run(uint32_t batches) {
  for (uint32_t i = 0U; i < batches; i++) {
    prv_batch();
    fake_sys_work_callbacks_invoke_pending();
  }
}

static int32_t prv_attr(struct pbl_sensor_chan_spec spec, enum pbl_sensor_attr attr) {
  int32_t val = -1;

  pbl_test_assert_eq(pbl_sensor_attr_get(SIM_PPG, spec, attr, &val), 0);
  return val;
}

PBL_TEST_SETUP(hrm_ppg) {
  s_backend = (typeof(s_backend)){};
  s_num_data = 0;
  s_accel = (HRMAccelData){};
  s_accel_releases = 0;
  s_now_us = 1000000U;
  pbl_test_assert_eq(pbl_device_init(&SIM_PPG->dev), 0);
  pbl_ppg_sim_set_pulse(SIM_PPG, 60U, 15U);
}

PBL_TEST_TEARDOWN(hrm_ppg) {
  hrm_ppg_stop();
  hrm_ppg_report_wear(true);
  fake_sys_work_callbacks_cleanup();
  fake_work_cleanup();
  s_work = nullptr;
  fake_malloc_set_largest_free_block(~(size_t)0);
}

// ---- tests -------------------------------------------------------------------

PBL_TEST(hrm_ppg, heart_rate_session_uses_green_and_ambient) {
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, false), 0);

  pbl_test_assert(hrm_ppg_is_running());
  pbl_test_assert_eq(s_backend.starts, 1);
  pbl_test_assert_eq(s_backend.session.sample_rate_hz, 25U);
  pbl_test_assert_eq(s_backend.session.num_channels, 2U);
  pbl_test_assert_eq(s_backend.session.channels[0].role, HRM_PPG_ROLE_GREEN);
  pbl_test_assert_eq(s_backend.session.channels[0].rx, 0U);
  pbl_test_assert_eq(s_backend.session.channels[1].role, HRM_PPG_ROLE_AMBIENT);
  pbl_test_assert_eq(s_backend.session.max_led_ua, 200000U);

  // Only the session channels sample
  pbl_test_assert_eq(prv_attr(GREEN, PBL_SENSOR_ATTR_ENABLE), 1);
  pbl_test_assert_eq(prv_attr(RED, PBL_SENSOR_ATTR_ENABLE), 0);
  pbl_test_assert_eq(prv_attr(GREEN, PBL_SENSOR_ATTR_SAMPLING_FREQUENCY), 25000);
  pbl_test_assert_eq(prv_attr(GREEN, PBL_SENSOR_ATTR_REPORT_LATENCY), 3200000);
}

PBL_TEST(hrm_ppg, low_latency_batches_every_second) {
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, true), 0);

  pbl_test_assert_eq(prv_attr(GREEN, PBL_SENSOR_ATTR_REPORT_LATENCY), 1000000);
}

PBL_TEST(hrm_ppg, hrv_samples_faster) {
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM | HRMFeature_HRV, false), 0);

  pbl_test_assert_eq(s_backend.session.sample_rate_hz, 100U);
  pbl_test_assert_eq(prv_attr(GREEN, PBL_SENSOR_ATTR_SAMPLING_FREQUENCY), 100000);
}

PBL_TEST(hrm_ppg, spo2_session_uses_red_and_infrared) {
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_SpO2, false), 0);

  pbl_test_assert_eq(s_backend.session.num_channels, 2U);
  pbl_test_assert_eq(s_backend.session.channels[0].role, HRM_PPG_ROLE_RED);
  pbl_test_assert_eq(s_backend.session.channels[1].role, HRM_PPG_ROLE_IR);
  pbl_test_assert_eq(prv_attr(GREEN, PBL_SENSOR_ATTR_ENABLE), 0);
  pbl_test_assert_eq(prv_attr(RED, PBL_SENSOR_ATTR_ENABLE), 1);
  pbl_test_assert_eq(prv_attr(RED, PBL_SENSOR_ATTR_TIA_RESISTANCE), 25000);
}

PBL_TEST(hrm_ppg, frames_carry_the_session_channels) {
  int32_t led_ua;
  int32_t gain_ohm;

  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, false), 0);
  led_ua = prv_attr(GREEN, PBL_SENSOR_ATTR_LED_CURRENT);
  gain_ohm = prv_attr(GREEN, PBL_SENSOR_ATTR_TIA_RESISTANCE);

  prv_run(1U);

  // 3.2 s of latency, but the front end holds 32 frames
  pbl_test_assert_eq(s_backend.num_frames, 32U);
  for (uint32_t i = 0U; i < s_backend.num_frames; i++) {
    const struct hrm_ppg_frame *frame = &s_backend.frames[i];

    pbl_test_assert(frame->value[0] > frame->value[1]);
    pbl_test_assert(frame->value[1] > 0);
    // The AGC may move the green settings, the first frame has the starting ones
    if (i == 0U) {
      pbl_test_assert_eq(frame->led_ua[0], led_ua);
      pbl_test_assert_eq(frame->gain_ohm[0], gain_ohm);
    }
    // The ambient channel has no LED; its settings are read back
    pbl_test_assert_eq(frame->led_ua[1], 0U);
    pbl_test_assert_eq(frame->gain_ohm[1], 100000U);
  }
}

PBL_TEST(hrm_ppg, frames_are_paired_with_the_accelerometer) {
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, false), 0);

  s_accel.num_samples = 40U;
  for (int16_t i = 0; i < 40; i++) {
    s_accel.data[i] = (AccelRawData){.x = i, .y = (int16_t)(-i), .z = 1000};
  }

  prv_run(1U);

  pbl_test_assert_eq(s_accel_releases, 1);
  // Both at 25 Hz: one sample per frame
  for (int16_t i = 0; i < 32; i++) {
    pbl_test_assert_eq(s_backend.frames[i].accel_mg[0], i);
    pbl_test_assert_eq(s_backend.frames[i].accel_mg[1], -i);
    pbl_test_assert_eq(s_backend.frames[i].accel_mg[2], 1000);
  }
}

PBL_TEST(hrm_ppg, accelerometer_holds_its_last_sample) {
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM | HRMFeature_HRV, false), 0);

  s_accel.num_samples = 2U;
  s_accel.data[0] = (AccelRawData){.x = 1};
  s_accel.data[1] = (AccelRawData){.x = 2};

  prv_run(1U);

  // At 100 Hz, four frames per sample, then the last one repeats
  pbl_test_assert_eq(s_backend.frames[0].accel_mg[0], 1);
  pbl_test_assert_eq(s_backend.frames[3].accel_mg[0], 1);
  pbl_test_assert_eq(s_backend.frames[4].accel_mg[0], 2);
  pbl_test_assert_eq(s_backend.frames[31].accel_mg[0], 2);
}

PBL_TEST(hrm_ppg, value_converts_to_photocurrent) {
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, false), 0);

  // No batch yet: no scale
  pbl_test_assert_eq(hrm_ppg_value_to_pa(HRM_PPG_ROLE_GREEN, 0U, 1000), 0);

  prv_run(1U);

  // 0.9 V over 2^23 codes at 250 kohm: 2^23 codes are 3.6 uA
  pbl_test_assert_near(hrm_ppg_value_to_pa(HRM_PPG_ROLE_GREEN, 0U, 8388608), 3600000, 1);
  pbl_test_assert_near(hrm_ppg_value_to_pa(HRM_PPG_ROLE_AMBIENT, 0U, 8388608), 9000000, 1);
  pbl_test_assert_eq(hrm_ppg_value_to_pa(HRM_PPG_ROLE_RED, 0U, 8388608), 0);
}

PBL_TEST(hrm_ppg, agc_runs_on_the_frames_and_resumes) {
  int32_t led_ua;

  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, false), 0);
  led_ua = prv_attr(GREEN, PBL_SENSOR_ATTR_LED_CURRENT);

  // Barely any light comes back
  pbl_ppg_sim_set_pulse(SIM_PPG, 60U, 0U);
  prv_run(3U);

  pbl_test_assert(prv_attr(GREEN, PBL_SENSOR_ATTR_LED_CURRENT) > led_ua);
  led_ua = prv_attr(GREEN, PBL_SENSOR_ATTR_LED_CURRENT);
  pbl_test_assert_eq(s_backend.frames[s_backend.num_frames - 1U].led_ua[0], led_ua);

  // A new session starts where the last one left off
  hrm_ppg_stop();
  pbl_test_assert_eq(
      pbl_sensor_attr_set(SIM_PPG, GREEN, PBL_SENSOR_ATTR_LED_CURRENT, &(int32_t){0}), 0);
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, false), 0);
  pbl_test_assert_eq(prv_attr(GREEN, PBL_SENSOR_ATTR_LED_CURRENT), led_ua);
}

PBL_TEST(hrm_ppg, processing_runs_in_chunks) {
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, false), 0);

  prv_batch();
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1U);

  // A chunk, then the rest is queued again behind other work
  fake_sys_work_callbacks_invoke(1);
  pbl_test_assert_eq(s_backend.num_frames, 8U);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1U);

  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(s_backend.num_frames, 32U);
  pbl_test_assert_eq(s_accel_releases, 1);
}

PBL_TEST(hrm_ppg, batches_while_processing_queue_once) {
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, false), 0);

  prv_batch();
  prv_batch();

  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1U);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(s_backend.num_frames, 64U);
}

PBL_TEST(hrm_ppg, full_ring_drops_frames) {
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, false), 0);

  // 288 frames for a ring of 256
  for (int i = 0; i < 9; i++) {
    prv_batch();
  }
  fake_sys_work_callbacks_invoke_pending();

  pbl_test_assert_eq(s_backend.num_frames, 256U);
}

PBL_TEST(hrm_ppg, restart_drops_the_queued_frames) {
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, false), 0);
  prv_batch();

  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, true), 0);
  pbl_test_assert_eq(s_backend.stops, 1);
  pbl_test_assert_eq(s_backend.starts, 2);

  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(s_backend.num_frames, 0U);
}

PBL_TEST(hrm_ppg, stop_stops_the_front_end) {
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, false), 0);
  prv_batch();

  hrm_ppg_stop();

  pbl_test_assert(!hrm_ppg_is_running());
  pbl_test_assert_eq(s_backend.stops, 1);
  pbl_test_assert_eq(prv_attr(GREEN, PBL_SENSOR_ATTR_SAMPLING_FREQUENCY), 0);
  pbl_test_assert_eq(prv_attr(GREEN, PBL_SENSOR_ATTR_REPORT_LATENCY), PBL_SENSOR_LATENCY_NONE);
  pbl_test_assert(fake_work_get_next() == nullptr);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(s_backend.num_frames, 0U);
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);

  // Stopping again does nothing
  hrm_ppg_stop();
  pbl_test_assert_eq(s_backend.stops, 1);
}

PBL_TEST(hrm_ppg, start_fails_without_memory) {
  fake_malloc_set_largest_free_block(16U);

  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, false), -ENOMEM);
  pbl_test_assert(!hrm_ppg_is_running());
}

PBL_TEST(hrm_ppg, start_fails_with_the_backend) {
  s_backend.start_ret = -EIO;

  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, false), -EIO);

  pbl_test_assert(!hrm_ppg_is_running());
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);
  pbl_test_assert(fake_work_get_next() == nullptr);
}

PBL_TEST(hrm_ppg, start_fails_without_the_front_end) {
  SIM_PPG->dev.state->status = PBL_DEVICE_FAILED;
  pbl_test_assert(hrm_ppg_start(HRMFeature_BPM, false) < 0);
  SIM_PPG->dev.state->status = PBL_DEVICE_READY;

  pbl_test_assert(!hrm_ppg_is_running());
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), 0);
}

PBL_TEST(hrm_ppg, scene_goes_to_the_backend) {
  hrm_ppg_set_scene(HRMActivityScene_Run);

  pbl_test_assert_eq(s_backend.scenes, 1);
  pbl_test_assert_eq(s_backend.scene, HRMActivityScene_Run);
}

PBL_TEST(hrm_ppg, bpm_is_reported) {
  hrm_ppg_report_bpm(72U, 150U);

  pbl_test_assert_eq(s_num_data, 1);
  pbl_test_assert_eq(s_data[0].features, HRMFeature_BPM);
  pbl_test_assert(!s_data[0].off_wrist);
  pbl_test_assert_eq(s_data[0].hrm_bpm, 72U);
  pbl_test_assert_eq(s_data[0].hrm_confidence, 100U);
}

PBL_TEST(hrm_ppg, implausible_bpm_is_dropped) {
  hrm_ppg_report_bpm(24U, 90U);
  hrm_ppg_report_bpm(241U, 90U);
  hrm_ppg_report_bpm(25U, 90U);
  hrm_ppg_report_bpm(240U, 90U);

  pbl_test_assert_eq(s_num_data, 4);
  pbl_test_assert_eq(s_data[0].hrm_bpm, 0U);
  pbl_test_assert_eq(s_data[0].hrm_confidence, 0U);
  pbl_test_assert_eq(s_data[1].hrm_bpm, 0U);
  pbl_test_assert_eq(s_data[2].hrm_bpm, 25U);
  pbl_test_assert_eq(s_data[3].hrm_bpm, 240U);
}

PBL_TEST(hrm_ppg, off_wrist_bpm_carries_no_value) {
  hrm_ppg_report_wear(false);
  hrm_ppg_report_bpm(72U, 90U);

  pbl_test_assert_eq(s_num_data, 1);
  pbl_test_assert(s_data[0].off_wrist);
  pbl_test_assert_eq(s_data[0].hrm_bpm, 0U);
}

PBL_TEST(hrm_ppg, spo2_is_reported) {
  hrm_ppg_report_spo2(97U, 120U, 3U, false);
  hrm_ppg_report_wear(false);
  hrm_ppg_report_spo2(90U, 50U, 1U, true);

  pbl_test_assert_eq(s_num_data, 2);
  pbl_test_assert_eq(s_data[0].features, HRMFeature_SpO2);
  pbl_test_assert_eq(s_data[0].spo2_percent, 97U);
  pbl_test_assert_eq(s_data[0].spo2_confidence, 100U);
  pbl_test_assert_eq(s_data[0].spo2_valid_level, 3U);
  pbl_test_assert(!s_data[0].spo2_invalid);
  pbl_test_assert(!s_data[0].off_wrist);
  pbl_test_assert(s_data[1].spo2_invalid);
  pbl_test_assert(s_data[1].off_wrist);
}

PBL_TEST(hrm_ppg, hrv_reports_each_valid_interval) {
  const int32_t rri_ms[] = {800, 0, -5, 70000, 810};

  hrm_ppg_report_hrv(rri_ms, PBL_ARRAY_SIZE(rri_ms), 200U);

  pbl_test_assert_eq(s_num_data, 2);
  pbl_test_assert_eq(s_data[0].features, HRMFeature_HRV);
  pbl_test_assert_eq(s_data[0].hrv_ppi_ms, 800U);
  pbl_test_assert_eq(s_data[0].hrv_confidence, 100U);
  pbl_test_assert_eq(s_data[1].hrv_ppi_ms, 810U);
}

PBL_TEST(hrm_ppg, off_wrist_hrv_is_one_empty_report) {
  const int32_t rri_ms[] = {800, 810};

  hrm_ppg_report_wear(false);
  hrm_ppg_report_hrv(rri_ms, PBL_ARRAY_SIZE(rri_ms), 90U);

  pbl_test_assert_eq(s_num_data, 1);
  pbl_test_assert(s_data[0].off_wrist);
  pbl_test_assert_eq(s_data[0].hrv_ppi_ms, 0U);
}

PBL_TEST(hrm_ppg, spo2_assumes_the_watch_is_worn) {
  hrm_ppg_report_wear(false);

  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_SpO2, false), 0);
  hrm_ppg_report_bpm(72U, 90U);
  pbl_test_assert(!s_data[0].off_wrist);

  // Back on the green path, the last verdict holds again
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, false), 0);
  hrm_ppg_report_bpm(72U, 90U);
  pbl_test_assert(s_data[1].off_wrist);
}
