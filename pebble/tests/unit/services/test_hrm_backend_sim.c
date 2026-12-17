/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/sensor/sim.h>

#include <fake_mutex.h>
#include <fake_sys_work.h>
#include <fake_work.h>
#include <pbl_test.h>
#include <pebble/services/hrm/hrm_ppg.h>
#include <pebble/services/hrm/hrm_sim.h>

const struct pbl_sensor *const PPG = SIM_PPG;

static uint64_t s_now_us;

uint64_t pbl_uptime_us(void) {
  return s_now_us;
}

uint64_t pbl_uptime_ms(void) {
  return s_now_us / 1000U;
}

static struct pbl_work *s_work;

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  bool queued = s_work == nullptr;

  s_work = work;
  return queued;
}

static HRMAccelData s_accel;
static int s_num_reports;
static HRMData s_last;

void hrm_manager_new_data_cb(const HRMData *data) {
  s_num_reports++;
  s_last = *data;
}

HRMAccelData *hrm_manager_get_accel_data(void) {
  return &s_accel;
}

void hrm_manager_release_accel_data(void) {
}

// Lets the front end sample for @p seconds, at least
static void prv_run(uint32_t seconds) {
  uint64_t end = s_now_us + (uint64_t)seconds * 1000000U;

  while (s_now_us < end) {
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
    fake_sys_work_callbacks_invoke_pending();
  }
}

static void prv_start(uint8_t bpm, int8_t grade) {
  hrm_sim_set_heart_rate(bpm, grade);
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_BPM, false), 0);
}

PBL_TEST_SETUP(hrm_backend_sim) {
  s_num_reports = 0;
  s_last = (HRMData){};
  s_now_us = 1000000U;
  pbl_test_assert_eq(pbl_device_init(&SIM_PPG->dev), 0);
}

PBL_TEST_TEARDOWN(hrm_backend_sim) {
  hrm_ppg_stop();
  fake_sys_work_callbacks_cleanup();
  fake_work_cleanup();
  s_work = nullptr;
}

PBL_TEST(hrm_backend_sim, measures_the_pulse) {
  prv_start(72U, 2);

  prv_run(30U);

  pbl_test_assert(s_num_reports > 0);
  pbl_test_assert_eq(s_last.features, HRMFeature_BPM);
  pbl_test_assert(!s_last.off_wrist);
  pbl_test_assert_near(s_last.hrm_bpm, 72, 1);
  pbl_test_assert_eq(s_last.hrm_confidence, 70U);
}

PBL_TEST(hrm_backend_sim, confidence_follows_the_perfusion) {
  prv_start(60U, 0);
  prv_run(30U);
  pbl_test_assert_near(s_last.hrm_bpm, 60, 1);
  pbl_test_assert_eq(s_last.hrm_confidence, 20U);

  // Grades above the last one are the last one
  hrm_sim_set_heart_rate(60U, 10);
  prv_run(30U);
  pbl_test_assert_near(s_last.hrm_bpm, 60, 1);
  pbl_test_assert_eq(s_last.hrm_confidence, 95U);
}

PBL_TEST(hrm_backend_sim, follows_a_new_rate) {
  prv_start(60U, 3);
  prv_run(30U);
  pbl_test_assert_near(s_last.hrm_bpm, 60, 1);

  hrm_sim_set_heart_rate(120U, 3);
  prv_run(30U);

  pbl_test_assert_near(s_last.hrm_bpm, 120, 1);
  pbl_test_assert_eq(s_last.hrm_confidence, 85U);
}

PBL_TEST(hrm_backend_sim, no_pulse_is_off_the_wrist) {
  prv_start(72U, -1);

  prv_run(30U);

  pbl_test_assert(s_num_reports > 0);
  pbl_test_assert(s_last.off_wrist);
  pbl_test_assert_eq(s_last.hrm_bpm, 0U);
}

PBL_TEST(hrm_backend_sim, back_on_the_wrist_measures_again) {
  prv_start(72U, -1);
  prv_run(30U);
  pbl_test_assert(s_last.off_wrist);

  hrm_sim_set_heart_rate(80U, 2);
  prv_run(60U);

  pbl_test_assert(!s_last.off_wrist);
  pbl_test_assert_near(s_last.hrm_bpm, 80, 1);
}

PBL_TEST(hrm_backend_sim, settles_before_reporting) {
  prv_start(72U, 2);

  // The baseline settles for 96 frames, then four beats are timed
  prv_run(4U);

  pbl_test_assert_eq(s_last.hrm_bpm, 0U);
}

PBL_TEST(hrm_backend_sim, spo2_session_has_no_green_to_measure) {
  hrm_sim_set_heart_rate(72U, 2);
  pbl_test_assert_eq(hrm_ppg_start(HRMFeature_SpO2, false), 0);

  prv_run(30U);

  pbl_test_assert_eq(s_num_reports, 0);
}

PBL_TEST(hrm_backend_sim, frames_after_stop_are_ignored) {
  const struct hrm_ppg_frame frame = {};

  HRM_PPG_BACKEND.stop();
  HRM_PPG_BACKEND.process(&frame);

  pbl_test_assert_eq(s_num_reports, 0);
}

PBL_TEST(hrm_backend_sim, has_no_scene) {
  pbl_test_assert(HRM_PPG_BACKEND.set_scene == nullptr);
  hrm_ppg_set_scene(HRMActivityScene_Run);
}
