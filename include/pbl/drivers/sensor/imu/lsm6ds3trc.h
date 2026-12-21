/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/regulator.h>
#include <pbl/drivers/sensor/driver.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_sensor_lsm6ds3trc LSM6DS3TR-C
 * @ingroup drivers_sensor
 * @brief ST LSM6DS3TR-C accelerometer, gyroscope and temperature sensor.
 *
 * Both share one FIFO, without tags, so the types batched in it sample at one frequency: the
 * higher of the two requested, which both then report. Batching and shake detection take the INT1
 * line; without it the part is only read. Reads power a sensor that is not sampling up for a
 * single measurement.
 *
 * @code{.c}
 * PBL_LSM6DS3TRC_DEFINE(s_imu, &s_i2c3, 0x6A, PBL_SENSOR_MOUNT_IDENTITY,
 *                       .int1 = PBL_IRQ_SPEC(&s_gpio1_intc, 31, PBL_IRQ_TYPE_EDGE_RISING),
 *                       .int1_in = PBL_GPIO(&s_gpio1, 31, 0));
 * const struct pbl_sensor *const ACCEL = &s_imu;
 * @endcode
 * @{
 */

/** @brief FIFO frame of one sensor, in bytes. */
#define LSM6DS3TRC_SENSOR_FRAME_SIZE 6U
/** @brief Bytes a batch buffer holds: 64 frames of both sensors, or 128 of one alone. */
#define LSM6DS3TRC_BUF_SIZE 768U
/** @brief Number of batch buffers. */
#define LSM6DS3TRC_NUM_BUFS 2U

/** @brief LSM6DS3TR-C driver state, owned by the driver. */
struct pbl_lsm6ds3trc_state {
  /** Accelerometer data rate requested, an index among the supported ones plus 1, 0 for none. */
  uint8_t accel_req;
  /** Gyroscope data rate requested, as @ref accel_req. */
  uint8_t gyro_req;
  /** Accelerometer data rate in effect, as @ref accel_req. */
  uint8_t accel_rate;
  /** Gyroscope data rate in effect, as @ref accel_req. */
  uint8_t gyro_rate;
  /** Acceleration range, an index among the supported ones. */
  uint8_t range;
  /** Report latency requested in microseconds, or #PBL_SENSOR_LATENCY_NONE. */
  int32_t latency_us;
  /** FIFO frames queued before an interrupt, 0 when not batching. */
  uint16_t fifo_frames;
  /** Shake detection is enabled. */
  bool shake;
  /** Shake threshold requested, in mm/s². */
  int32_t shake_mm_s2;
  /** Shake threshold in use, the requested one rounded up to a step of the range, in mm/s². */
  int32_t shake_applied_mm_s2;
  /** A shake is being reported, until the motion ends. */
  bool motion_active;
  /** Interrupt servicing work. */
  struct pbl_work work;
  /** Servicing again while the line stays high. */
  struct pbl_delayed_work recheck;
};

/** @brief LSM6DS3TR-C accelerometer and gyroscope. */
struct pbl_lsm6ds3trc {
  /** Sensor, child of the I2C bus. */
  struct pbl_sensor sensor;
  /** Driver state. */
  struct pbl_lsm6ds3trc_state *state;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** INT1 interrupt line, not connected if the part is only read. */
  struct pbl_irq_spec int1;
  /** INT1 input, to read back the pad level, none without @ref int1. */
  struct pbl_gpio int1_in;
  /** Supply, or NULL. */
  const struct pbl_regulator *supply;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_sensor_ops pbl_lsm6ds3trc_ops;
extern const struct pbl_sensor_chan pbl_lsm6ds3trc_chans[7];
/** @endcond */

/**
 * @brief Define an LSM6DS3TR-C.
 *
 * Only one instance is supported.
 *
 * @param sym Symbol of the instance, a struct pbl_sensor.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param _mount Mounting, from PBL_SENSOR_MOUNT_MATRIX().
 * @param ... Designated initializers of the remaining, optional fields: @c int1, @c int1_in and
 *            @c supply.
 */
#define PBL_LSM6DS3TRC_DEFINE(sym, _bus, _addr, _mount, ...)                                  \
  PBL_SENSOR_STREAM_STATE_DEFINE(sym, LSM6DS3TRC_NUM_BUFS, LSM6DS3TRC_BUF_SIZE);              \
  static struct pbl_lsm6ds3trc_state sym##_lsm6ds3trc_state;                                  \
  PBL_DEVICE_INSTANCE(sym, struct pbl_lsm6ds3trc, struct pbl_sensor, sensor) = {              \
    .sensor = PBL_SENSOR_INIT(sym, "lsm6ds3trc", &(_bus)->dev, &pbl_lsm6ds3trc_ops,           \
                              pbl_lsm6ds3trc_chans, PBL_BIT(PBL_SENSOR_EVENT_SHAKE), _mount), \
    .state = &sym##_lsm6ds3trc_state,                                                         \
    .i2c = PBL_I2C_DEV(_bus, _addr),                                                          \
    __VA_ARGS__,                                                                              \
  }

/** @} */
