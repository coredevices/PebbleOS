/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/sensor/driver.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_sensor_mag3110 MAG3110
 * @ingroup drivers_sensor
 * @brief NXP MAG3110 magnetometer.
 *
 * While sampling, the part raises its interrupt line for every new sample, and the driver reports
 * each one. Without an interrupt line the part is only read: reads run a single measurement when
 * not sampling.
 *
 * @code{.c}
 * PBL_MAG3110_DEFINE(s_mag3110, &s_i2c1, 0x0E, PBL_SENSOR_MOUNT_MATRIX(0, 1, 0, -1, 0, 0, 0, 0, 1),
 *                    .irq = PBL_IRQ_SPEC(&s_gpiof_intc, 14, PBL_IRQ_TYPE_EDGE_RISING),
 *                    .irq_in = PBL_GPIO(&s_gpiof, 14, 0));
 * const struct pbl_sensor *const MAG = &s_mag3110;
 * @endcode
 * @{
 */

/** @brief Frame size in bytes (X, Y, Z, 16 bits each). */
#define MAG3110_FRAME_SIZE 6U

/** @brief MAG3110 driver state, owned by the driver. */
struct pbl_mag3110_state {
  /** Output data rate, an index among the supported ones plus 1, 0 when not sampling. */
  uint8_t rate;
  /** Frames are reported as they are sampled. */
  bool report;
  /** Sample read only to clear it. */
  uint8_t discard[MAG3110_FRAME_SIZE];
  /** Time of the last interrupt, in microseconds of uptime. */
  uint64_t irq_time_us;
  /** Interrupt servicing work. */
  struct pbl_work work;
  /** Servicing again after a failed read while the line stays high. */
  struct pbl_delayed_work recheck;
};

/** @brief MAG3110 magnetometer. */
struct pbl_mag3110 {
  /** Sensor, child of the I2C bus. */
  struct pbl_sensor sensor;
  /** Driver state. */
  struct pbl_mag3110_state *state;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** Data ready interrupt line, not connected if the part is only read. */
  struct pbl_irq_spec irq;
  /** Data ready input, to read back the pad level, none without @ref irq. */
  struct pbl_gpio irq_in;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_sensor_ops pbl_mag3110_ops;
extern const struct pbl_sensor_chan pbl_mag3110_chans[3];
/** @endcond */

/**
 * @brief Define a MAG3110.
 *
 * Only one instance is supported.
 *
 * @param sym Symbol of the instance, a struct pbl_sensor.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param _mount Mounting, from PBL_SENSOR_MOUNT_MATRIX().
 * @param ... Designated initializers of the optional fields: @c irq and @c irq_in.
 */
#define PBL_MAG3110_DEFINE(sym, _bus, _addr, _mount, ...)                                        \
  PBL_SENSOR_STREAM_STATE_DEFINE(sym, 2, MAG3110_FRAME_SIZE);                                    \
  static struct pbl_mag3110_state sym##_mag3110_state;                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_mag3110, struct pbl_sensor, sensor) = {                    \
    .sensor = PBL_SENSOR_INIT(sym, "mag3110", &(_bus)->dev, &pbl_mag3110_ops, pbl_mag3110_chans, \
                              0U, _mount),                                                       \
    .state = &sym##_mag3110_state,                                                               \
    .i2c = PBL_I2C_DEV(_bus, _addr) __VA_OPT__(, ) __VA_ARGS__,                                  \
  }

/** @} */
