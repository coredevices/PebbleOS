/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/spi.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_sensor_bmi160 BMI160
 * @ingroup drivers_sensor
 * @brief Bosch BMI160 accelerometer and gyroscope, on SPI.
 *
 * Both share one FIFO, without headers, so the types batched in it sample at one frequency: the
 * higher of the two requested, which both then report. Batching and shake detection take the
 * interrupt line; without one the part is only read. Reads power a sensor that is not sampling up
 * for a single measurement.
 *
 * @code{.c}
 * PBL_BMI160_DEFINE(s_bmi160, &s_spi1, 0, 5000000, PBL_SPI_MODE_0,
 *                   PBL_SENSOR_MOUNT_MATRIX(1, 0, 0, 0, 1, 0, 0, 0, -1),
 *                   .irq = PBL_IRQ_SPEC(&s_gpiog_intc, 5, PBL_IRQ_TYPE_EDGE_RISING),
 *                   .irq_in = PBL_GPIO(&s_gpiog, 5, 0), .int_pin = BMI160_INT1);
 * const struct pbl_sensor *const ACCEL = &s_bmi160;
 * @endcode
 * @{
 */

/** @brief The interrupt line is on the INT1 pin. */
#define BMI160_INT1 1U
/** @brief The interrupt line is on the INT2 pin. */
#define BMI160_INT2 2U

/** @brief FIFO frame of one sensor, in bytes. */
#define BMI160_SENSOR_FRAME_SIZE 6U
/** @brief Bytes a batch buffer holds: 64 frames of both sensors, or 128 of acceleration alone. */
#define BMI160_BUF_SIZE 768U
/** @brief Number of batch buffers. */
#define BMI160_NUM_BUFS 2U

/** @brief BMI160 driver state, owned by the driver. */
struct pbl_bmi160_state {
  /** Accelerometer data rate requested, an index among the supported ones plus 1, 0 for none. */
  uint8_t accel_req;
  /** Gyroscope data rate requested, an index among the supported ones plus 1, 0 for none. */
  uint8_t gyro_req;
  /** Accelerometer data rate in effect, as @ref accel_req. */
  uint8_t accel_rate;
  /** Gyroscope data rate in effect, as @ref gyro_req. */
  uint8_t gyro_rate;
  /** Accelerometer power mode. */
  uint8_t acc_pmu;
  /** Gyroscope power mode. */
  uint8_t gyr_pmu;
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

/** @brief BMI160 accelerometer and gyroscope. */
struct pbl_bmi160 {
  /** Sensor, child of the SPI bus. */
  struct pbl_sensor sensor;
  /** Driver state. */
  struct pbl_bmi160_state *state;
  /** SPI device. */
  struct pbl_spi_dev spi;
  /** Interrupt line, not connected if the part is only read. */
  struct pbl_irq_spec irq;
  /** Interrupt input, to read back the pad level, none without @ref irq. */
  struct pbl_gpio irq_in;
  /** Pin of the interrupt line: #BMI160_INT1 or #BMI160_INT2. */
  uint8_t int_pin;
  /**
   * Interrupt line of the other pin, not connected when one pin is wired. With both, the FIFO
   * watermark goes to INT1 and motion to INT2.
   */
  struct pbl_irq_spec irq2;
  /** Input of @ref irq2, to read back the pad level. */
  struct pbl_gpio irq2_in;
  /** The interrupt pin is open drain. */
  bool open_drain;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_sensor_ops pbl_bmi160_ops;
extern const struct pbl_sensor_chan pbl_bmi160_chans[7];
/** @endcond */

/**
 * @brief Define a BMI160 on SPI.
 *
 * Only one instance is supported.
 *
 * @param sym Symbol of the instance, a struct pbl_sensor.
 * @param _bus SPI bus.
 * @param _cs Chip select index.
 * @param _max_hz Maximum clock frequency, in Hz.
 * @param _mode SPI mode flags, mode 0 or 3.
 * @param _mount Mounting, from PBL_SENSOR_MOUNT_MATRIX().
 * @param ... Designated initializers of the remaining fields: @c int_pin and @c open_drain, and
 *            the optional @c irq, @c irq_in, @c irq2 and @c irq2_in.
 */
#define PBL_BMI160_DEFINE(sym, _bus, _cs, _max_hz, _mode, _mount, ...)                        \
  PBL_SENSOR_STREAM_STATE_DEFINE(sym, BMI160_NUM_BUFS, BMI160_BUF_SIZE);                      \
  static struct pbl_bmi160_state sym##_bmi160_state;                                          \
  PBL_DEVICE_INSTANCE(sym, struct pbl_bmi160, struct pbl_sensor, sensor) = {                  \
    .sensor = PBL_SENSOR_INIT(sym, "bmi160", &(_bus)->dev, &pbl_bmi160_ops, pbl_bmi160_chans, \
                              PBL_BIT(PBL_SENSOR_EVENT_SHAKE), _mount),                       \
    .state = &sym##_bmi160_state,                                                             \
    .spi = PBL_SPI_DEV(_bus, _cs, _max_hz, _mode),                                            \
    __VA_ARGS__,                                                                              \
  }

/** @} */
