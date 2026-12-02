/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/accel.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_accel_driver Accelerometer drivers
 * @ingroup drivers_accel
 * @brief Interface for accelerometer drivers.
 *
 * A driver embeds a struct pbl_accel in its instance, sets it up with PBL_ACCEL_STATE_DEFINE()
 * and PBL_ACCEL_INIT(), implements the struct pbl_accel_ops the class calls, and reports with
 * pbl_accel_report_samples(), pbl_accel_report_sample() and pbl_accel_report_event().
 * @{
 */

/**
 * @brief Driver operations.
 *
 * Called with the device lock held. See the class functions for their semantics.
 */
struct pbl_accel_ops {
  /** Bring the hardware up. Returns 0, -ENODEV if the part does not answer, or a negative errno. */
  int (*init)(const struct pbl_accel *accel);
  /** Optional. Set whether the sensor is mounted rotated by 180 degrees. */
  int (*set_rotated)(const struct pbl_accel *accel, bool rotated);
  /** Set the sampling interval, returning the one used in @p actual_us. */
  int (*set_sampling_interval)(const struct pbl_accel *accel, uint32_t interval_us,
                               uint32_t *actual_us);
  /** Get the sampling interval. */
  uint32_t (*get_sampling_interval)(const struct pbl_accel *accel);
  /** Set the maximum number of samples to batch. */
  int (*set_num_samples)(const struct pbl_accel *accel, uint32_t num_samples);
  /** Get the depth of the hardware FIFO. */
  uint32_t (*get_max_num_samples)(const struct pbl_accel *accel);
  /** Read the most recent sample. */
  int (*peek)(const struct pbl_accel *accel, struct pbl_accel_sample *sample);
  /** Optional. Enable or disable shake detection. */
  int (*set_shake_detection)(const struct pbl_accel *accel, bool on);
  /** Optional. Enable or disable double tap detection. */
  int (*set_double_tap_detection)(const struct pbl_accel *accel, bool on);
  /** Optional. Select high or normal shake sensitivity. */
  int (*set_shake_sensitivity_high)(const struct pbl_accel *accel, bool high);
  /** Optional. Set the normal shake sensitivity, 0 to 100. */
  int (*set_shake_sensitivity_percent)(const struct pbl_accel *accel, uint8_t percent);
};

/** @brief Class runtime state. */
struct pbl_accel_state {
  /** Device lock. */
  struct pbl_mutex lock;
  /** Listener, or NULL. */
  const struct pbl_accel_listener *listener;
  /** Shake detection enabled. */
  bool shake_detection;
  /** Double tap detection enabled. */
  bool double_tap_detection;
};

/** @brief An accelerometer. */
struct pbl_accel {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_accel_ops *ops;
  /** Runtime state. */
  struct pbl_accel_state *state;
};

/**
 * @brief Define the class state of accelerometer @p sym, for the @c PBL_*_DEFINE() macro of a
 * driver.
 *
 * @param sym Symbol of the accelerometer instance.
 */
#define PBL_ACCEL_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);     \
  static struct pbl_accel_state sym##_accel_state = {.lock = PBL_MUTEX_INITIALIZER}

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_accel_class;
/** @endcond */

/**
 * @brief Initializer for the struct pbl_accel of accelerometer @p sym.
 *
 * @param sym Symbol of the accelerometer instance, with its state defined by
 *            PBL_ACCEL_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, such as the I2C bus, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_ACCEL_INIT(sym, _name, _parent, _ops)                                            \
  {                                                                                          \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_accel_dev_init, _parent, &pbl_accel_class), \
    .ops = (_ops),                                                                           \
    .state = &sym##_accel_state,                                                             \
  }

/**
 * @brief Device init of every accelerometer: calls the driver's init with the lock held.
 *
 * @param dev Accelerometer device.
 * @return 0 or a negative errno.
 */
int pbl_accel_dev_init(const struct pbl_device *dev);

/**
 * @brief Report a batch of samples to the listener.
 *
 * Called by the driver from thread context with the device lock held, samples in increasing time
 * order.
 *
 * @param accel Accelerometer.
 * @param batch Batch, valid for the duration of the call.
 */
void pbl_accel_report_samples(const struct pbl_accel *accel, const AccelRawBatch *batch);

/**
 * @brief Report a single sample to the listener, as a one-sample batch.
 *
 * Same rules as pbl_accel_report_samples().
 *
 * @param accel Accelerometer.
 * @param sample Sample.
 */
void pbl_accel_report_sample(const struct pbl_accel *accel, const struct pbl_accel_sample *sample);

/**
 * @brief Report an event to the listener.
 *
 * Called by the driver from thread context with the device lock held, while detection of that
 * event type is enabled.
 *
 * @param accel Accelerometer.
 * @param event Event.
 */
void pbl_accel_report_event(const struct pbl_accel *accel, const struct pbl_accel_event *event);

/** @} */
