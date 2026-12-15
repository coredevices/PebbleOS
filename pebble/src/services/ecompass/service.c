/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/sensor.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/trig.h>
#include <pbl/wire/wire.h>

#include <pebble/applib/accel_service.h>
#include <pebble/applib/compass_service.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/core/task_domains.h>
#include <pebble/services/battery/battery_state.h>
#include <pebble/services/ecompass.h>
#include <pebble/syscall/syscall.h>
#include <pebble/system/panic.h>

PBL_LOG_MODULE_DEFINE(service_ecompass, CONFIG_SERVICE_ECOMPASS_LOG_LEVEL);

// Duration (in minutes) to run high-frequency sampling during compass calibration.
// Defaults to 2 minutes, but some platforms (e.g., Asterix) require longer.
#ifdef CONFIG_BOARD_ASTERIX
#define ECOMPASS_CALIBRATION_FAST_MINUTES 6
#else
#define ECOMPASS_CALIBRATION_FAST_MINUTES 2
#endif

#define ECOMPASS_SAMPLING_FREQUENCY_MHZ       5000
#define ECOMPASS_CALIB_SAMPLING_FREQUENCY_MHZ 20000

static CompassStatus s_current_cal_status = CompassStatusDataInvalid;
static int16_t s_active_corr[3] = {};

static bool s_service_init = false;
static bool s_saved_corr_present = false;
static int16_t s_saved_corr[3] = {};

static int32_t s_last_heading = -1; // the last heading we found

typedef struct {
  int16_t x;
  int16_t y;
  int16_t z;
} MagData;

static MagData s_mag_sample;

// Worn the other way up: X and Y point the other way.
static bool s_rotated;

// Guards s_mag_sample and s_rotated
static PBL_MUTEX_DEFINE(s_mag_mutex);

//////////////////////////////////////////////////////////////////////////////////
// Calibration state variables
static void prv_calibration_time_expired_cb(struct pbl_work *work);

static bool s_high_freq_calib_active = false;
static bool s_calib_run = false;
static struct pbl_wallclock_work s_cb_info;

//////////////////////////////////////////////////////////////////////////////////
// Compass subscription state variables

static uint8_t s_compass_subscribers_count = 0;
static bool s_compass_subscribers[NumPebbleTask] = {};

static void prv_heading_subscribers_changed(const struct pbl_wire_domain *domain, bool subscribed);

PBL_WIRE_USER_CHANNEL_DEFINE_TRACKED(ecompass_heading_chan, prv_heading_subscribers_changed,
                                     &main_workq);

//////////////////////////////////////////////////////////////////////////////////
// Accel service state variables

static AccelServiceState *s_accel_session = nullptr;
static bool s_charger_plugged = false;
static AccelRawData s_accel_data = {};

//////////////////////////////////////////////////////////////////////////////////
// Private calibration handlers

static void prv_get_roll_and_pitch(AccelRawData *d, int32_t *rollp, int32_t *pitchp) {
  if ((d->x == 0) && (d->y == 0) && (d->z == 0)) {
    *rollp = *pitchp = 0;
    return;
  }

  int32_t roll = atan2_lookup(d->y, d->z);

  int32_t act_ang = (roll * 360) / TRIG_MAX_ANGLE;
  if (act_ang > 180) {
    roll = roll - TRIG_MAX_ANGLE;
  }

  int32_t pitch =
      atan2_lookup(-d->x, (d->y * sin_lookup(roll) + d->z * cos_lookup(roll)) / TRIG_MAX_RATIO);

  // solution repeats every 180 degrees
  if (pitch > (TRIG_MAX_ANGLE / 4)) { // > 90 degrees
    if (pitch < ((270 * TRIG_MAX_ANGLE) / 360)) {
      pitch -= (TRIG_MAX_ANGLE / 2);
    } else {
      pitch -= TRIG_MAX_ANGLE;
    }
  }

  *rollp = roll;
  *pitchp = pitch;
}

static int32_t prv_correct_for_roll_and_pitch(AccelRawData *accel_data, MagData *mag_data,
                                              int32_t roll, int32_t pitch) {
  int32_t mx = mag_data->x - s_active_corr[0];
  int32_t my = mag_data->y - s_active_corr[1];
  int32_t mz = mag_data->z - s_active_corr[2];

  int32_t mx_rot, my_rot;

  // per freescale AN4249, roll is unstable close to vertical but pitch is ok
  int32_t corr = 0;
  if (PBL_TRIGANGLE_TO_DEG(pitch) > 82) {
    pitch = TRIG_MAX_ANGLE / 4;
    roll = 0;
  } else if (accel_data->z < 0) {
    // the watch has been flipped over. If someone is viewing the watch
    // at a pitch > 90 degrees, this means the heading will rotate around
    // on them (since technically, the 'front' of the watch is pointing
    // at them.) Flip the heading back around in this case.
    corr = TRIG_MAX_ANGLE / 2;
  }

  mx_rot = (mx * cos_lookup(pitch)) / TRIG_MAX_RATIO;
  mx_rot += (((my * sin_lookup(pitch)) / TRIG_MAX_RATIO) * sin_lookup(roll)) / TRIG_MAX_RATIO;
  mx_rot += (((mz * sin_lookup(pitch)) / TRIG_MAX_RATIO) * cos_lookup(roll)) / TRIG_MAX_RATIO;

  my_rot = mz * sin_lookup(roll) - my * cos_lookup(roll);
  my_rot /= TRIG_MAX_RATIO;

  int32_t heading = (atan2_lookup(-my_rot, mx_rot) + corr) % TRIG_MAX_ANGLE;
  return (heading);
}

//////////////////////////////////////////////////////////////////////////////////
// Private handlers for compass service

static void prv_calibration_time_expired_cb(struct pbl_work *work) {
  PBL_LOG_DBG(
      "Calibration time expired, complete, or app exit, "
      "dropping back to low frequency");

  if (pbl_sensor_attr_set(MAG, PBL_SENSOR_SPEC(PBL_SENSOR_MAGN), PBL_SENSOR_ATTR_SAMPLING_FREQUENCY,
                          &(int32_t){ECOMPASS_SAMPLING_FREQUENCY_MHZ}) != 0) {
    PBL_LOG_WRN("Could not drop back to low frequency");
  }

  s_high_freq_calib_active = false;
  pbl_wallclock_work_stop(&s_cb_info);
}

static void prv_accel_for_compass_handler(AccelRawData *d, uint32_t num_samples,
                                          uint64_t timestamp) {
  int32_t x = 0, y = 0, z = 0;

  // 1st order butterworth filter with a cutoff freq of 0.02Fs
  static int32_t xp = 0, yp = 0, zp = 0;
  static int32_t xr = 0, yr = 0, zr = 0;

  for (uint32_t i = 0; i < num_samples; i++) {
    xr = (305 * d[i].x + 305 * xp + 9391 * xr) / 10000;
    yr = (305 * d[i].y + 305 * yp + 9391 * yr) / 10000;
    zr = (305 * d[i].z + 305 * zp + 9391 * zr) / 10000;
    xp = d[i].x;
    yp = d[i].y;
    zp = d[i].z;
    x += xr;
    y += yr;
    z += zr;
  }

  x /= (int)num_samples;
  y /= (int)num_samples;
  z /= (int)num_samples;

  // TODO: could this ever be called in the middle of prv_handle_sample?
  // map accel data to NED coordinate system
  s_accel_data.x = y;
  s_accel_data.y = x;
  s_accel_data.z = -z;
}

static void prv_compass_data_service_stop(PebbleTask task) {
  if (s_compass_subscribers[task]) {
    s_compass_subscribers[task] = false;

    if (--s_compass_subscribers_count == 0) {
      // If this was the last subscribed process, then stop the compass
      // service
      if (s_high_freq_calib_active) {
        prv_calibration_time_expired_cb(nullptr);
        s_calib_run = false;
      }
      accel_session_data_unsubscribe(s_accel_session);
      accel_session_delete(s_accel_session);
      s_accel_session = nullptr;
      (void)pbl_sensor_attr_set(MAG, PBL_SENSOR_SPEC(PBL_SENSOR_MAGN),
                                PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, &(int32_t){0});
    }
  }
  PBL_LOG_DBG("subscribers %" PRIu8, s_compass_subscribers_count);
}

static void prv_compass_data_service_start(PebbleTask task) {
  prv_compass_data_service_stop(task);
  s_compass_subscribers[task] = true;
  if (++s_compass_subscribers_count == 1) {
    // If this is the first subscriber to the compass service, start sampling
    PBL_ASSERTN(s_accel_session == nullptr);

    s_accel_session = accel_session_create();
    accel_session_raw_data_subscribe(s_accel_session, ACCEL_SAMPLING_25HZ, 5,
                                     prv_accel_for_compass_handler);

    (void)pbl_sensor_attr_set(MAG, PBL_SENSOR_SPEC(PBL_SENSOR_MAGN),
                              PBL_SENSOR_ATTR_SAMPLING_FREQUENCY,
                              &(int32_t){ECOMPASS_SAMPLING_FREQUENCY_MHZ});
  }
  PBL_LOG_DBG("subscribers %" PRIu8, s_compass_subscribers_count);
}

static void prv_heading_subscribers_changed(const struct pbl_wire_domain *domain, bool subscribed) {
  const PebbleTask task = pebble_task_for_wire_domain(domain);
  if (subscribed) {
    prv_compass_data_service_start(task);
  } else {
    prv_compass_data_service_stop(task);
  }
}

void ecompass_set_rotated(bool rotated) {
  pbl_mutex_lock(&s_mag_mutex, PBL_FOREVER);
  s_rotated = rotated;
  pbl_mutex_unlock(&s_mag_mutex);
}

static void prv_handle_sample(struct pbl_work *work);
static PBL_WORK_DEFINE(s_sample_work, prv_handle_sample);

static void prv_mag_batch_cb(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch,
                             void *user_data) {
  int32_t nt[3];

  const uint16_t num_frames = pbl_sensor_num_frames(batch, PBL_SENSOR_MAGN);

  if (num_frames == 0U || pbl_sensor_decode(sensor, batch, PBL_SENSOR_SPEC(PBL_SENSOR_MAGN),
                                            1000000000U, num_frames - 1U, 1U, nt) < 0) {
    return;
  }

  pbl_mutex_lock(&s_mag_mutex, PBL_FOREVER);
  if (s_rotated) {
    nt[0] = -nt[0];
    nt[1] = -nt[1];
  }

  s_mag_sample = (MagData){
    .x = (int16_t)(nt[0] / 100),
    .y = (int16_t)(nt[1] / 100),
    .z = (int16_t)(nt[2] / 100),
  };
  pbl_mutex_unlock(&s_mag_mutex);

  pbl_work_submit(&main_workq, &s_sample_work);
}

static const struct pbl_sensor_listener s_mag_listener = {
  .batch = prv_mag_batch_cb,
};

//////////////////////////////////////////////////////////////////////////////////
// Public API

void ecompass_handle_battery_state_change_event(PreciseBatteryChargeState new_state) {
  if (new_state.is_plugged) {
    s_charger_plugged = true;
    s_current_cal_status = CompassStatusDataInvalid;
    memset(s_active_corr, 0x00, sizeof(s_active_corr));
    s_saved_corr_present = false;
  } else if (s_charger_plugged) {
    // we have unplugged the charger, initiate recalibration
    s_charger_plugged = false;
    s_calib_run = false; // trigger a rerun of fast compass calibration
    PBL_LOG_DBG("Restarting calibration after charge event");
  }
}

static void prv_battery_state_changed(void *data, void *context) {
  ecompass_handle_battery_state_change_event(battery_get_precise_charge_state());
}

static struct pbl_wire_subscriber s_battery_state_subscriber = {
  .chan = &battery_state_chan,
  .fn = prv_battery_state_changed,
};

void ecompass_service_init(void) {
  s_service_init = true;
  pbl_wire_subscribe(&s_battery_state_subscriber);
  pbl_wallclock_work_init(&s_cb_info, prv_calibration_time_expired_cb);

  int ret = pbl_sensor_set_listener(MAG, &s_mag_listener);
  PBL_ASSERTN(ret == 0);
  (void)pbl_sensor_attr_set(MAG, PBL_SENSOR_SPEC(PBL_SENSOR_MAGN), PBL_SENSOR_ATTR_REPORT_LATENCY,
                            &(int32_t){0});
}

static void prv_handle_sample(struct pbl_work *work) {
  static int samples_collected = 0;

  if (launcher_panic_get_current_error()) {
    return;
  }

  // Samples are reported for any magnetometer user
  if (s_compass_subscribers_count == 0) {
    return;
  }

  MagData mag_data;
  pbl_mutex_lock(&s_mag_mutex, PBL_FOREVER);
  mag_data = s_mag_sample;
  pbl_mutex_unlock(&s_mag_mutex);

  // industry standard for heading coordinates uses NED convention (check out
  // Freescale's AN4248 or ST's AN3192 as examples). Therefore, we map pebbles
  // coordinate system (ENU) to NED in this service module
  int16_t my_orig = mag_data.y;
  mag_data.y = mag_data.x;
  mag_data.x = my_orig;
  mag_data.z = -mag_data.z;

  samples_collected++;

  // don't perform any calibration if the charger is plugged in
  if (!s_charger_plugged && (s_current_cal_status != CompassStatusCalibrated)) {
    // if we haven't tried to calibrate yet, run at a higher sampling rate
    // for a short duration in order to finish calibration more quickly
    if (!s_calib_run) {
      ecomp_corr_reset();
      (void)pbl_sensor_attr_set(MAG, PBL_SENSOR_SPEC(PBL_SENSOR_MAGN),
                                PBL_SENSOR_ATTR_SAMPLING_FREQUENCY,
                                &(int32_t){ECOMPASS_CALIB_SAMPLING_FREQUENCY_MHZ});
      pbl_wallclock_work_start(&pbl_sys_workq_high, &s_cb_info, 60,
                               ECOMPASS_CALIBRATION_FAST_MINUTES);
      s_calib_run = true;
      s_high_freq_calib_active = true;
      samples_collected = 0;
      return; // if we are switching to high freq mode, don't use 1st sample
    }

    if (samples_collected < 5) {
      return; // wait a few samples for ramp up error to stabilize
    }

    int16_t new_corr[3];
    MagCalStatus cal_status = ecomp_corr_add_raw_mag_sample(
        (int16_t *)&mag_data, (s_saved_corr_present) ? s_saved_corr : nullptr, new_corr);

    if (cal_status != MagCalStatusNoSolution) {
      PBL_LOG_INFO("%s : %d %d %d (type = %d)", "Mag Corr", (int)new_corr[0], (int)new_corr[1],
                   (int)new_corr[2], (int)cal_status);
    }

    bool locked_sol = (cal_status == MagCalStatusNewLockedSolutionAvail);
    if (locked_sol || ((cal_status == MagCalStatusNewSolutionAvail) && !s_saved_corr_present)) {
      s_current_cal_status = CompassStatusCalibrating;
      for (int i = 0; i < 3; i++) {
        if ((s_active_corr[i] == 0) || locked_sol) {
          s_active_corr[i] = new_corr[i];
          continue;
        }

        // smooth out noise from solutions while we wait for a locked set
        const int alpha = 30; // greater alpha leads to less smoothing
        new_corr[i] = ((new_corr[i] - s_active_corr[i]) * alpha) / 100;
        s_active_corr[i] += new_corr[i];
      }
    }

    if (s_high_freq_calib_active && (cal_status == MagCalStatusNoSolution) &&
        ((samples_collected % 4) != 0)) {
      return; // only bubble up every 4th sample to app land with high samp rate
    }

    if ((cal_status == MagCalStatusNewLockedSolutionAvail) ||
        (cal_status == MagCalStatusSavedSampleMatch)) {
      if (s_high_freq_calib_active) {
        prv_calibration_time_expired_cb(nullptr);
      }
      s_current_cal_status = CompassStatusCalibrated;
      for (int i = 0; i < 3; i++) {
        s_active_corr[i] = new_corr[i];
      }
      s_saved_corr_present = true;
    }
  }

  // get the most recent accel readings
  AccelRawData accel_data = s_accel_data;
  int32_t roll = 0, pitch = 0;
  prv_get_roll_and_pitch(&accel_data, &roll, &pitch);

  s_last_heading = prv_correct_for_roll_and_pitch(&accel_data, &mag_data, roll, pitch);
  pbl_wire_publish(&ecompass_heading_chan,
                   ecompass_heading_pack(s_last_heading, (uint8_t)s_current_cal_status));
}

bool ecompass_task_subscribed(PebbleTask task) {
  return s_compass_subscribers[task];
}

void ecompass_get_last_heading(CompassHeadingData *data) {
  *data = (CompassHeadingData){
    .magnetic_heading = s_last_heading,
    .true_heading = s_last_heading,
    .compass_status = s_current_cal_status,
    .is_declination_valid = false
  };
}

//////////////////////////////////////////////////////////////////////////////////
// System call handlers

PBL_SYSCALL(bool, sys_ecompass_service_subscribed) {
  return ecompass_task_subscribed(pebble_task_get_current());
}

PBL_SYSCALL(void, sys_ecompass_get_last_heading, (OUT, CompassHeadingData *, data)) {
  ecompass_get_last_heading(data);
}
