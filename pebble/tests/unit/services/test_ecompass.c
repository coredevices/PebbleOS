/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/sensor.h>
#include <pbl/util/size.h>
#include <pbl/util/trig.h>

#include <fake_pebble_tasks.h>
#include <fake_work.h>
#include <fff.h>
#include <pbl_test.h>
#include <pebble/applib/accel_service_private.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/task_domains.h>
#include <pebble/services/battery/battery_state.h>
#include <pebble/services/ecompass.h>
#include <pebble/syscalls.h>

#define MAG_LOW_MHZ   5000
#define MAG_CALIB_MHZ 20000
#define FIELD_NT      40000
// Two degrees, for the integer trigonometry
#define HEADING_TOLERANCE (TRIG_MAX_ANGLE / 180)

DEFINE_FFF_GLOBALS;

FAKE_VOID_FUNC(ecomp_corr_reset);
FAKE_VALUE_FUNC(MagCalStatus, ecomp_corr_add_raw_mag_sample, int16_t *, int16_t *, int16_t *);

// ---- magnetometer ------------------------------------------------------------

const struct pbl_sensor *const MAG = (const struct pbl_sensor *)&MAG;

static const struct pbl_sensor_listener *s_listener;
static int32_t s_mag_mhz = -1;
static int32_t s_mag_latency_us = -2;
static int32_t s_field_nt[3];
static int s_decode_ret;

int pbl_sensor_set_listener(const struct pbl_sensor *sensor,
                            const struct pbl_sensor_listener *listener) {
  s_listener = listener;
  return 0;
}

int pbl_sensor_attr_set(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  pbl_test_assert(sensor == MAG);
  pbl_test_assert_eq(spec.type, PBL_SENSOR_MAGN);
  if (attr == PBL_SENSOR_ATTR_SAMPLING_FREQUENCY) {
    s_mag_mhz = *val;
  } else if (attr == PBL_SENSOR_ATTR_REPORT_LATENCY) {
    s_mag_latency_us = *val;
  }
  return 0;
}

uint16_t pbl_sensor_num_frames(const struct pbl_sensor_batch *batch, enum pbl_sensor_type type) {
  return batch->num_frames;
}

int pbl_sensor_decode(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch,
                      struct pbl_sensor_chan_spec spec, uint32_t scale, uint16_t first,
                      uint16_t count, int32_t *out) {
  pbl_test_assert_eq(scale, 1000000000U);
  pbl_test_assert_eq(first, batch->num_frames - 1U);
  if (s_decode_ret < 0) {
    return s_decode_ret;
  }
  memcpy(out, s_field_nt, sizeof(s_field_nt));
  return 1;
}

// ---- accelerometer -----------------------------------------------------------

static AccelServiceState s_session;
static int s_sessions;
static AccelRawDataHandler s_accel_handler;
static AccelSamplingRate s_accel_rate;
static uint32_t s_accel_samples;

AccelServiceState *accel_session_create(void) {
  s_sessions++;
  return &s_session;
}

void accel_session_delete(AccelServiceState *session) {
  pbl_test_assert(session == &s_session);
  s_sessions--;
}

void accel_session_raw_data_subscribe(AccelServiceState *session, AccelSamplingRate sampling_rate,
                                      uint32_t samples_per_update, AccelRawDataHandler handler) {
  s_accel_handler = handler;
  s_accel_rate = sampling_rate;
  s_accel_samples = samples_per_update;
}

void accel_session_data_unsubscribe(AccelServiceState *session) {
  s_accel_handler = nullptr;
}

// ---- heading channel ---------------------------------------------------------

struct heading {
  CompassHeading magnetic_heading;
  uint8_t calib_status;
};

static struct pbl_wire_domain s_domains[NumPebbleTask];
static unsigned int s_num_headings;
static struct heading s_last_heading;

PebbleTask pebble_task_for_wire_domain(const struct pbl_wire_domain *domain) {
  return (PebbleTask)(domain - s_domains);
}

void pbl_wire_publish(struct pbl_wire_channel *chan, void *data) {
  pbl_test_assert(chan == &ecompass_heading_chan);
  s_num_headings++;
  s_last_heading.magnetic_heading = ecompass_heading_unpack(data, &s_last_heading.calib_status);
}

static void prv_unsubscribe(PebbleTask task) {
  ecompass_heading_chan.changed(&s_domains[task], false);
}

// ---- Main --------------------------------------------------------------------

struct pbl_workq main_workq;

static struct pbl_work *s_sample_work;
static int s_num_sample_submits;
static uint32_t s_launcher_panic_error;

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  pbl_test_assert(q == &main_workq);
  s_sample_work = work;
  s_num_sample_submits++;
  return true;
}

uint32_t launcher_panic_get_current_error(void) {
  return s_launcher_panic_error;
}

// ---- battery state -----------------------------------------------------------

static PreciseBatteryChargeState s_battery_state;
static struct pbl_wire_subscriber *s_battery_state_subscriber;

PreciseBatteryChargeState battery_get_precise_charge_state(void) {
  return s_battery_state;
}

void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber) {
  if (subscriber->chan == &battery_state_chan) {
    s_battery_state_subscriber = subscriber;
  }
}

// ---- helpers -----------------------------------------------------------------

// A magnetometer batch with the field, in the watch frame (x to 3 o'clock, y to 12 o'clock)
static void prv_mag(int32_t x, int32_t y, int32_t z) {
  const struct pbl_sensor_batch batch = {.num_frames = 3U};

  s_field_nt[0] = x;
  s_field_nt[1] = y;
  s_field_nt[2] = z;
  s_listener->batch(MAG, &batch, s_listener->user_data);
}

// The accelerometer settles on a reading
static void prv_accel(int16_t x, int16_t y, int16_t z) {
  AccelRawData data[5];

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(data); i++) {
    data[i] = (AccelRawData){.x = x, .y = y, .z = z};
  }
  pbl_test_assert(s_accel_handler != nullptr);
  for (int i = 0; i < 200; i++) {
    s_accel_handler(data, PBL_ARRAY_SIZE(data), 0U);
  }
}

static void prv_subscribe(PebbleTask task) {
  ecompass_heading_chan.changed(&s_domains[task], true);
}

static void prv_charger(bool plugged) {
  s_battery_state.is_plugged = plugged;
  s_battery_state_subscriber->fn(nullptr, s_battery_state_subscriber->context);
}

// Handles a sample, returning the heading it publishes
static bool prv_handle(struct heading *e) {
  s_num_headings = 0U;
  s_last_heading = (struct heading){};
  pbl_test_assert(s_sample_work != nullptr);
  s_sample_work->fn(s_sample_work);
  *e = s_last_heading;
  return s_num_headings > 0U;
}

static int32_t prv_heading_of(int32_t x, int32_t y, int32_t z) {
  struct heading e;

  prv_mag(x, y, z);
  pbl_test_assert(prv_handle(&e));
  return e.magnetic_heading;
}

static void prv_assert_heading(int32_t heading, int32_t expected) {
  int32_t diff = (heading - expected + TRIG_MAX_ANGLE) % TRIG_MAX_ANGLE;

  if (diff > TRIG_MAX_ANGLE / 2) {
    diff -= TRIG_MAX_ANGLE;
  }
  pbl_test_assert_msg(diff >= -HEADING_TOLERANCE && diff <= HEADING_TOLERANCE,
                      "heading %ld, expected %ld", (long)heading, (long)expected);
}

// Subscribes with the charger plugged, which leaves calibration out
static void prv_subscribe_uncalibrated(void) {
  prv_charger(true);
  prv_subscribe(PebbleTask_App);
  prv_accel(0, 0, -1000);
}

// Starts calibrating and lets the field settle, up to the first sample given to calibration
static void prv_start_calibration(void) {
  struct heading e;

  prv_subscribe(PebbleTask_App);
  prv_accel(0, 0, -1000);
  prv_mag(0, FIELD_NT, 0);
  pbl_test_assert(!prv_handle(&e));
  pbl_test_assert_eq(ecomp_corr_reset_fake.call_count, 1);
  for (int i = 0; i < 4; i++) {
    pbl_test_assert(!prv_handle(&e));
  }
  pbl_test_assert_eq(ecomp_corr_add_raw_mag_sample_fake.call_count, 0);
}

static int16_t s_solution[3];

static MagCalStatus prv_solution(int16_t *sample, int16_t *saved, int16_t *new_corr) {
  memcpy(new_corr, s_solution, sizeof(s_solution));
  return ecomp_corr_add_raw_mag_sample_fake.return_val;
}

PBL_TEST_SETUP(ecompass) {
  RESET_FAKE(ecomp_corr_reset);
  RESET_FAKE(ecomp_corr_add_raw_mag_sample);
  FFF_RESET_HISTORY();
  ecomp_corr_add_raw_mag_sample_fake.custom_fake = prv_solution;
  memset(s_solution, 0, sizeof(s_solution));
  s_num_sample_submits = 0;
  s_launcher_panic_error = 0;
  s_decode_ret = 0;
  stub_pebble_tasks_set_current(PebbleTask_App);
  ecompass_service_init();
}

PBL_TEST_TEARDOWN(ecompass) {
  for (int task = 0; task < NumPebbleTask; task++) {
    prv_unsubscribe((PebbleTask)task);
  }
  pbl_test_assert_eq(s_sessions, 0);
  // Forgets the calibration
  prv_charger(true);
  prv_charger(false);
  ecompass_set_rotated(false);
  fake_wallclock_work_cleanup();
}

// ---- tests -------------------------------------------------------------------

PBL_TEST(ecompass, init_listens_to_every_sample) {
  pbl_test_assert(s_listener != nullptr);
  pbl_test_assert_eq(s_mag_latency_us, 0);
  pbl_test_assert(s_battery_state_subscriber != nullptr);
  // Subscriptions are handled on Main
  pbl_test_assert(ecompass_heading_chan.changed != nullptr);
  pbl_test_assert(ecompass_heading_chan.changed_q == &main_workq);
}

PBL_TEST(ecompass, first_subscriber_starts_sampling) {
  prv_subscribe(PebbleTask_App);

  pbl_test_assert_eq(s_sessions, 1);
  pbl_test_assert_eq(s_accel_rate, ACCEL_SAMPLING_25HZ);
  pbl_test_assert_eq(s_accel_samples, 5U);
  pbl_test_assert_eq(s_mag_mhz, MAG_LOW_MHZ);
  pbl_test_assert(sys_ecompass_service_subscribed());

  stub_pebble_tasks_set_current(PebbleTask_Worker);
  pbl_test_assert(!sys_ecompass_service_subscribed());
}

PBL_TEST(ecompass, last_subscriber_stops_sampling) {
  prv_subscribe(PebbleTask_App);
  prv_subscribe(PebbleTask_Worker);
  // Subscribing again counts once
  prv_subscribe(PebbleTask_Worker);
  pbl_test_assert_eq(s_sessions, 1);

  prv_unsubscribe(PebbleTask_App);
  pbl_test_assert_eq(s_sessions, 1);
  pbl_test_assert_eq(s_mag_mhz, MAG_LOW_MHZ);

  prv_unsubscribe(PebbleTask_Worker);
  pbl_test_assert_eq(s_sessions, 0);
  pbl_test_assert(s_accel_handler == nullptr);
  pbl_test_assert_eq(s_mag_mhz, 0);
}

PBL_TEST(ecompass, nothing_without_subscribers) {
  struct heading e;

  prv_mag(0, FIELD_NT, 0);
  pbl_test_assert(!prv_handle(&e));
}

PBL_TEST(ecompass, mag_samples_are_handled_on_main) {
  prv_mag(1, 2, 3);

  pbl_test_assert_eq(s_num_sample_submits, 1);
}

PBL_TEST(ecompass, samples_ignored_in_launcher_panic) {
  struct heading e;

  prv_subscribe_uncalibrated();
  s_launcher_panic_error = 1;
  prv_mag(0, FIELD_NT, 0);
  pbl_test_assert(!prv_handle(&e));
}

PBL_TEST(ecompass, empty_or_bad_batches_are_dropped) {
  const struct pbl_sensor_batch empty = {.num_frames = 0U};

  s_listener->batch(MAG, &empty, nullptr);
  pbl_test_assert_eq(s_num_sample_submits, 0);

  s_decode_ret = -EINVAL;
  prv_mag(1, 2, 3);
  pbl_test_assert_eq(s_num_sample_submits, 0);
}

PBL_TEST(ecompass, heading_of_a_flat_watch) {
  prv_subscribe_uncalibrated();

  // 12 o'clock to magnetic north, then the watch turned: the heading goes counter-clockwise
  prv_assert_heading(prv_heading_of(0, FIELD_NT, 0), 0);
  prv_assert_heading(prv_heading_of(FIELD_NT, 0, 0), TRIG_MAX_ANGLE / 4);
  prv_assert_heading(prv_heading_of(0, -FIELD_NT, 0), TRIG_MAX_ANGLE / 2);
  prv_assert_heading(prv_heading_of(-FIELD_NT, 0, 0), 3 * TRIG_MAX_ANGLE / 4);
  prv_assert_heading(prv_heading_of(FIELD_NT, FIELD_NT, 0), TRIG_MAX_ANGLE / 8);
}

PBL_TEST(ecompass, heading_ignores_the_vertical_field) {
  prv_subscribe_uncalibrated();

  prv_assert_heading(prv_heading_of(0, FIELD_NT, -2 * FIELD_NT), 0);
  prv_assert_heading(prv_heading_of(FIELD_NT, 0, 2 * FIELD_NT), TRIG_MAX_ANGLE / 4);
}

// The field of a 60 degree dip, 40 uT, in a watch tilted 30 degrees
#define B_H 20000
#define B_V 34641

PBL_TEST(ecompass, heading_is_tilt_compensated) {
  prv_subscribe_uncalibrated();

  // 12 o'clock to the north, raised
  prv_accel(0, -500, -866);
  prv_assert_heading(prv_heading_of(0, 0, -2 * B_H), 0);

  // 12 o'clock to the north, 3 o'clock lowered
  prv_accel(500, 0, -866);
  prv_assert_heading(prv_heading_of(B_V / 2, B_H, -B_V * 866 / 1000), 0);

  // 12 o'clock to the north, lowered
  prv_accel(0, 500, -866);
  prv_assert_heading(prv_heading_of(0, 2 * B_V, -B_H), 0);

  // 12 o'clock to the north, 3 o'clock raised
  prv_accel(-500, 0, -866);
  prv_assert_heading(prv_heading_of(-B_V / 2, B_H, -B_V * 866 / 1000), 0);

  // 12 o'clock to the west, raised
  prv_accel(0, -500, -866);
  prv_assert_heading(prv_heading_of(B_H, -B_V / 2, -B_V * 866 / 1000), TRIG_MAX_ANGLE / 4);
}

PBL_TEST(ecompass, heading_of_a_watch_face_down) {
  prv_subscribe_uncalibrated();

  prv_accel(0, 0, 1000);
  int32_t heading = prv_heading_of(0, FIELD_NT, 0);

  pbl_test_assert(heading >= 0 && heading < TRIG_MAX_ANGLE);
}

PBL_TEST(ecompass, heading_of_a_vertical_watch) {
  prv_subscribe_uncalibrated();

  // Standing on its 6 o'clock edge
  prv_accel(0, -1000, 0);
  int32_t heading = prv_heading_of(0, 0, -FIELD_NT);

  pbl_test_assert(heading >= 0 && heading < TRIG_MAX_ANGLE);
}

PBL_TEST(ecompass, heading_without_accel_data_assumes_flat) {
  prv_subscribe_uncalibrated();

  prv_accel(0, 0, 0);
  prv_assert_heading(prv_heading_of(FIELD_NT, 0, 0), TRIG_MAX_ANGLE / 4);
}

PBL_TEST(ecompass, rotated_watch_flips_the_heading) {
  prv_subscribe_uncalibrated();

  ecompass_set_rotated(true);
  prv_assert_heading(prv_heading_of(0, FIELD_NT, 0), TRIG_MAX_ANGLE / 2);
  prv_assert_heading(prv_heading_of(FIELD_NT, 0, 0), 3 * TRIG_MAX_ANGLE / 4);
}

PBL_TEST(ecompass, last_heading_is_kept) {
  CompassHeadingData data;

  prv_subscribe_uncalibrated();
  prv_assert_heading(prv_heading_of(FIELD_NT, 0, 0), TRIG_MAX_ANGLE / 4);

  sys_ecompass_get_last_heading(&data);
  prv_assert_heading(data.magnetic_heading, TRIG_MAX_ANGLE / 4);
  pbl_test_assert_eq(data.true_heading, data.magnetic_heading);
  pbl_test_assert_eq(data.compass_status, CompassStatusDataInvalid);
  pbl_test_assert(!data.is_declination_valid);
}

PBL_TEST(ecompass, plugged_in_reports_invalid_data) {
  struct heading e;

  prv_subscribe_uncalibrated();
  prv_mag(0, FIELD_NT, 0);

  for (int i = 0; i < 10; i++) {
    pbl_test_assert(prv_handle(&e));
    pbl_test_assert_eq(e.calib_status, CompassStatusDataInvalid);
  }
  pbl_test_assert_eq(ecomp_corr_reset_fake.call_count, 0);
  pbl_test_assert_eq(ecomp_corr_add_raw_mag_sample_fake.call_count, 0);
}

PBL_TEST(ecompass, calibration_samples_fast_for_a_while) {
  prv_start_calibration();

  pbl_test_assert_eq(s_mag_mhz, MAG_CALIB_MHZ);
  pbl_test_assert(s_fake_wallclock_started[0] != nullptr);
  pbl_test_assert_eq(s_fake_wallclock_started[0]->unit_ms, 60000U);
  pbl_test_assert_eq(s_fake_wallclock_started[0]->every, 2U);

  fake_wallclock_work_advance(60U, 2U);

  pbl_test_assert_eq(s_mag_mhz, MAG_LOW_MHZ);
  pbl_test_assert(s_fake_wallclock_started[0] == nullptr);
}

PBL_TEST(ecompass, fast_calibration_reports_every_fourth_sample) {
  struct heading e;
  int events = 0;

  prv_start_calibration();
  ecomp_corr_add_raw_mag_sample_fake.return_val = MagCalStatusNoSolution;

  for (int i = 0; i < 16; i++) {
    events += prv_handle(&e) ? 1 : 0;
  }

  pbl_test_assert_eq(events, 4);
  pbl_test_assert_eq(ecomp_corr_add_raw_mag_sample_fake.call_count, 16);
  pbl_test_assert_eq(e.calib_status, CompassStatusDataInvalid);

  // Once back to the low rate, every sample
  fake_wallclock_work_advance(60U, 2U);
  events = 0;
  for (int i = 0; i < 4; i++) {
    events += prv_handle(&e) ? 1 : 0;
  }
  pbl_test_assert_eq(events, 4);
}

PBL_TEST(ecompass, solution_corrects_the_field) {
  struct heading e;

  prv_start_calibration();

  // A hard iron offset pointing the raw field west, removed by the correction (NED order)
  prv_mag(-FIELD_NT, FIELD_NT, 0);
  s_solution[0] = 0;
  s_solution[1] = (int16_t)(-FIELD_NT / 100);
  s_solution[2] = 0;
  ecomp_corr_add_raw_mag_sample_fake.return_val = MagCalStatusNewSolutionAvail;

  while (!prv_handle(&e)) {
  }

  pbl_test_assert_eq(e.calib_status, CompassStatusCalibrating);
  prv_assert_heading(e.magnetic_heading, 0);
}

PBL_TEST(ecompass, solutions_are_smoothed) {
  struct heading e;

  prv_start_calibration();
  prv_mag(0, FIELD_NT, 0);
  ecomp_corr_add_raw_mag_sample_fake.return_val = MagCalStatusNewSolutionAvail;

  // The first solution is taken as is, in NED order and tenths of uT
  s_solution[0] = 100;
  s_solution[1] = 100;
  s_solution[2] = 100;
  pbl_test_assert(prv_handle(&e));
  prv_assert_heading(e.magnetic_heading, atan2_lookup(-100, 300));

  // The next ones move it by 30% of the difference: east from 100 to 130
  s_solution[1] = 200;
  pbl_test_assert(prv_handle(&e));
  prv_assert_heading(e.magnetic_heading, atan2_lookup(-130, 300));
  pbl_test_assert_eq(e.calib_status, CompassStatusCalibrating);
}

PBL_TEST(ecompass, locked_solution_completes_calibration) {
  struct heading e;

  prv_start_calibration();
  prv_mag(0, FIELD_NT, 0);
  s_solution[0] = 50;
  s_solution[1] = 60;
  s_solution[2] = 70;
  ecomp_corr_add_raw_mag_sample_fake.return_val = MagCalStatusNewLockedSolutionAvail;

  pbl_test_assert(prv_handle(&e));

  pbl_test_assert_eq(e.calib_status, CompassStatusCalibrated);
  pbl_test_assert_eq(s_mag_mhz, MAG_LOW_MHZ);
  pbl_test_assert(s_fake_wallclock_started[0] == nullptr);

  // Calibrated: no more calibration, the locked correction stays
  pbl_test_assert(prv_handle(&e));
  pbl_test_assert_eq(ecomp_corr_add_raw_mag_sample_fake.call_count, 1);
  prv_assert_heading(e.magnetic_heading, atan2_lookup(-60, 400 - 50));
}

PBL_TEST(ecompass, calibration_survives_resubscribing) {
  struct heading e;

  prv_start_calibration();
  ecomp_corr_add_raw_mag_sample_fake.return_val = MagCalStatusNewLockedSolutionAvail;
  pbl_test_assert(prv_handle(&e));

  prv_unsubscribe(PebbleTask_App);
  prv_subscribe(PebbleTask_App);

  pbl_test_assert(prv_handle(&e));
  pbl_test_assert_eq(e.calib_status, CompassStatusCalibrated);
  pbl_test_assert_eq(ecomp_corr_add_raw_mag_sample_fake.call_count, 1);
}

PBL_TEST(ecompass, unsubscribing_while_calibrating_restarts_it) {
  struct heading e;

  prv_start_calibration();
  prv_unsubscribe(PebbleTask_App);
  pbl_test_assert_eq(s_mag_mhz, 0);
  pbl_test_assert(s_fake_wallclock_started[0] == nullptr);

  prv_subscribe(PebbleTask_App);
  pbl_test_assert(!prv_handle(&e));
  pbl_test_assert_eq(ecomp_corr_reset_fake.call_count, 2);
  pbl_test_assert_eq(s_mag_mhz, MAG_CALIB_MHZ);
}

PBL_TEST(ecompass, saved_match_completes_calibration) {
  struct heading e;

  prv_start_calibration();
  prv_mag(0, FIELD_NT, 0);
  s_solution[0] = 100;
  ecomp_corr_add_raw_mag_sample_fake.return_val = MagCalStatusSavedSampleMatch;

  pbl_test_assert(prv_handle(&e));

  pbl_test_assert_eq(e.calib_status, CompassStatusCalibrated);
  pbl_test_assert_eq(s_mag_mhz, MAG_LOW_MHZ);
  prv_assert_heading(e.magnetic_heading, 0);
}

PBL_TEST(ecompass, charging_forgets_the_calibration) {
  struct heading e;

  prv_start_calibration();
  ecomp_corr_add_raw_mag_sample_fake.return_val = MagCalStatusNewLockedSolutionAvail;
  pbl_test_assert(prv_handle(&e));
  pbl_test_assert_eq(e.calib_status, CompassStatusCalibrated);

  prv_charger(true);
  pbl_test_assert(prv_handle(&e));
  pbl_test_assert_eq(e.calib_status, CompassStatusDataInvalid);

  // Unplugged: calibrated again from scratch at the high rate
  prv_charger(false);
  pbl_test_assert(!prv_handle(&e));
  pbl_test_assert_eq(s_mag_mhz, MAG_CALIB_MHZ);
  pbl_test_assert_eq(ecomp_corr_reset_fake.call_count, 2);
}
