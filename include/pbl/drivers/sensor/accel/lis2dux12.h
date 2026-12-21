/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/sensor/driver.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_sensor_lis2dux12 LIS2DU12 and LIS2DUX12
 * @ingroup drivers_sensor
 * @brief ST LIS2DU12 and LIS2DUX12 accelerometers.
 *
 * The LIS2DUX12 also counts steps, as #PBL_SENSOR_STEPS. Its counter has 16 bits, which the driver
 * extends on every read: read it at least once every 65535 steps.
 *
 * Changing the sampling frequency, the range or whether steps are counted waits for the sample in
 * progress, up to 90 ms at 12.5 Hz.
 *
 * @code{.c}
 * PBL_LIS2DUX12_DEFINE(s_lis2dux12, &s_i2c1, 0x19, PBL_SENSOR_MOUNT_IDENTITY,
 *                      .int1 = ...,
 *                      .int1_in = ...);
 *
 * const struct pbl_sensor *const ACCEL = &s_lis2dux12;
 * @endcode
 * @{
 */

/** @brief FIFO depth in samples. */
#define LIS2DUX12_FIFO_SIZE 128
/** @brief Largest FIFO watermark in samples, what its threshold field holds. */
#define LIS2DUX12_FIFO_WTM_MAX 127
/** @brief Sample size in bytes (X, Y, Z, 16 bits each). */
#define LIS2DUX12_SAMPLE_SIZE_BYTES 6
/** @brief FIFO word size of the LIS2DUX12 in bytes (tag byte plus sample). */
#define LIS2DUX12_FIFO_WORD_SIZE_BYTES 7
/** @brief Number of FIFO read buffers. */
#define LIS2DUX12_NUM_BUFS 2

struct pbl_lis2dux12;

/** @brief LIS2DU12 and LIS2DUX12 driver state, owned by the driver. */
struct pbl_lis2dux12_state {
  /** Device, for the work items. */
  const struct pbl_lis2dux12 *dev;
  /** Services INT1. */
  struct pbl_work work;
  /** Services INT1 again while it stays asserted, as it then has no more edges. */
  struct pbl_delayed_work recheck;

  /** Sampling rate requested, an index among the supported ones. */
  uint8_t rate;
  /** Range requested, an index among the supported ones. */
  uint8_t range;
  /** Report latency requested in microseconds, or #PBL_SENSOR_LATENCY_NONE. */
  int32_t latency_us;
  /** Shake detection requested. */
  bool shake;
  /** Shake threshold requested, in mm/s². */
  int32_t shake_mm_s2;
  /** Step counting requested. */
  bool steps;

  /** CTRL5 value applied: rate, bandwidth and range. */
  uint8_t ctrl5;
  /** FIFO watermark applied in samples, 0 while the FIFO is off. */
  uint8_t fifo_wtm;
  /** Shake threshold register value applied. */
  uint8_t wk_ths;
  /** Shakes are routed to INT1. */
  bool shake_routed;
  /** The step counter is running. */
  bool steps_on;
  /** Uptime from which CTRL5 and FIFO_CTRL may be written, in microseconds. */
  uint64_t ctrl_free_us;
  /** Uptime from which shakes are valid, once the filter settled, in microseconds. */
  uint64_t shake_valid_us;

  /** Measured sampling interval. */
  struct pbl_sensor_rate interval;
  /** Frames reported since the last read timed by the INT1 interrupt. */
  uint32_t interval_frames;
  /** Time of the last INT1 interrupt, in microseconds of uptime. */
  uint64_t int1_time_us;
  /** @ref int1_time_us is yet to be used. */
  bool int1_time_valid;
  /** Wake-up condition currently asserted, to report a shake once per assertion. */
  bool wake_active;

  /** Most recent sample from the FIFO, returned by reads while streaming. */
  uint8_t last_sample[LIS2DUX12_SAMPLE_SIZE_BYTES];
  /** Time of @ref last_sample, in microseconds of uptime. */
  uint64_t last_sample_us;
  /** @ref last_sample holds a sample. */
  bool last_sample_valid;

  /** Steps counted since boot. */
  int32_t steps_total;
  /** Step counter of the part as last read. */
  uint16_t steps_hw;
};

/** @cond INTERNAL_HIDDEN */
struct pbl_lis2dux12_part;

extern const struct pbl_lis2dux12_part pbl_lis2du12_part;
extern const struct pbl_lis2dux12_part pbl_lis2dux12_part;
extern const struct pbl_sensor_ops pbl_lis2dux12_ops;
extern const struct pbl_sensor_chan pbl_lis2du12_chans[3];
extern const struct pbl_sensor_chan pbl_lis2dux12_chans[4];
/** @endcond */

/** @brief LIS2DU12 or LIS2DUX12 accelerometer. */
struct pbl_lis2dux12 {
  /** Sensor, child of the I2C bus. */
  struct pbl_sensor sensor;
  /** Driver state. */
  struct pbl_lis2dux12_state *state;
  /** Which of the parts it is. */
  const struct pbl_lis2dux12_part *part;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** INT1 interrupt line, rising edge. Without one streaming and shakes are not supported. */
  struct pbl_irq_spec int1;
  /** INT1 input, to read back the pad level, none without @ref int1. */
  struct pbl_gpio int1_in;
};

/**
 * @brief Define a LIS2DU12.
 *
 * @param sym Symbol of the instance, a struct pbl_sensor.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param _mount Mounting, from PBL_SENSOR_MOUNT_MATRIX().
 * @param ... Designated initializers of the optional fields: @c int1 and @c int1_in.
 */
#define PBL_LIS2DU12_DEFINE(sym, _bus, _addr, _mount, ...)                                  \
  PBL_SENSOR_STREAM_STATE_DEFINE(sym, LIS2DUX12_NUM_BUFS,                                   \
                                 LIS2DUX12_FIFO_SIZE *LIS2DUX12_SAMPLE_SIZE_BYTES);         \
  static struct pbl_lis2dux12_state sym##_lis2du12_state;                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_lis2dux12, struct pbl_sensor, sensor) = {             \
    .sensor = PBL_SENSOR_INIT(sym, "lis2du12", &(_bus)->dev, &pbl_lis2dux12_ops,            \
                              pbl_lis2du12_chans, PBL_BIT(PBL_SENSOR_EVENT_SHAKE), _mount), \
    .state = &sym##_lis2du12_state,                                                         \
    .part = &pbl_lis2du12_part,                                                             \
    .i2c = PBL_I2C_DEV(_bus, _addr) __VA_OPT__(, ) __VA_ARGS__,                             \
  }

/**
 * @brief Define a LIS2DUX12.
 *
 * @param sym Symbol of the instance, a struct pbl_sensor.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param _mount Mounting, from PBL_SENSOR_MOUNT_MATRIX().
 * @param ... Designated initializers of the optional fields: @c int1 and @c int1_in.
 */
#define PBL_LIS2DUX12_DEFINE(sym, _bus, _addr, _mount, ...)                                  \
  PBL_SENSOR_STREAM_STATE_DEFINE(sym, LIS2DUX12_NUM_BUFS,                                    \
                                 LIS2DUX12_FIFO_SIZE *LIS2DUX12_FIFO_WORD_SIZE_BYTES);       \
  static struct pbl_lis2dux12_state sym##_lis2dux12_state;                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_lis2dux12, struct pbl_sensor, sensor) = {              \
    .sensor = PBL_SENSOR_INIT(sym, "lis2dux12", &(_bus)->dev, &pbl_lis2dux12_ops,            \
                              pbl_lis2dux12_chans, PBL_BIT(PBL_SENSOR_EVENT_SHAKE), _mount), \
    .state = &sym##_lis2dux12_state,                                                         \
    .part = &pbl_lis2dux12_part,                                                             \
    .i2c = PBL_I2C_DEV(_bus, _addr) __VA_OPT__(, ) __VA_ARGS__,                              \
  }

/** @} */
