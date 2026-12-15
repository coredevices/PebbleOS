/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/sensor/driver.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_sensor_lsm6dso LSM6DSO
 * @ingroup drivers_sensor
 * @brief ST LSM6DSO accelerometer and gyroscope.
 *
 * Both share one FIFO and the report latency, but sample at their own frequencies. A batch holds
 * the FIFO words of both, found by type. The gyroscope is only measured with CONFIG_SENSOR_GYRO.
 *
 * @code{.c}
 * PBL_LSM6DSO_DEFINE(s_lsm6dso, &s_i2c2, 0x6A,
 *                    PBL_SENSOR_MOUNT_MATRIX(-1, 0, 0, 0, 1, 0, 0, 0, 1),
 *                    .int1 = ...,
 *                    .int1_in = ...);
 *
 * const struct pbl_sensor *const ACCEL = &s_lsm6dso;
 * @endcode
 * @{
 */

/** @brief Sample size in bytes (X, Y, Z, 16 bits each). */
#define LSM6DSO_SAMPLE_SIZE_BYTES 6
/** @brief FIFO word size in bytes as read from FIFO_DATA_OUT (tag byte plus sample). */
#define LSM6DSO_FIFO_WORD_SIZE_BYTES 7
/** @brief Largest FIFO watermark used, in words of either sensor (the FIFO holds up to 512). */
#define LSM6DSO_FIFO_THRESHOLD 128
/** @brief Read capacity in words, sized to the watermark. */
#define LSM6DSO_FIFO_SIZE LSM6DSO_FIFO_THRESHOLD
#ifdef CONFIG_SENSOR_GYRO
/** @brief Offset of a FIFO read in its buffer, past a leading word and aligned for DMA. */
#define LSM6DSO_FIFO_READ_OFFSET PBL_DCACHE_ROUND_UP(LSM6DSO_FIFO_WORD_SIZE_BYTES)
/** @brief Number of channels: the accelerometer's, then the gyroscope's. */
#define LSM6DSO_NUM_CHANS 6
#else
#define LSM6DSO_FIFO_READ_OFFSET 0
#define LSM6DSO_NUM_CHANS        3
#endif
/** @brief Number of FIFO read buffers. */
#define LSM6DSO_NUM_BUFS 2

/** @brief LSM6DSO driver state, owned by the driver. */
struct pbl_lsm6dso_state {
  /** Shake detection requested. */
  bool shake_detection_enabled;
  /** Double tap detection requested. */
  bool double_tap_detection_enabled;
  /** Accelerometer sampling interval in microseconds, 0 when not sampling. */
  uint32_t sampling_interval_us;
  /** Accelerometer sampling interval requested, 0 when only events keep it sampling. */
  uint32_t req_interval_us;
  /** Gyroscope sampling interval in microseconds, 0 when off. */
  uint32_t gyro_interval_us;
  /** Gyroscope sampling interval requested, 0 when off. */
  uint32_t gyro_req_us;
  /** The accelerometer is in ultra-low-power mode. */
  bool ulp;
  /** The timestamp counter runs. */
  bool ts_on;
  /** Timestamp counter tick in nanoseconds. */
  uint16_t ts_tick_ns;
  /** Last timestamp word read from the FIFO. */
  uint32_t fifo_ts;
  /** @ref fifo_ts is valid. */
  bool fifo_ts_valid;
  /** Report latency requested in microseconds, or #PBL_SENSOR_LATENCY_NONE. */
  int32_t latency_us;
  /** FIFO watermark in words, derived from the report latency, 0 for no batches. */
  uint16_t num_samples;
  /** The FIFO is batching: a sampling interval and a report latency are set. */
  bool fifo_on;
  /** Range in effect, an index among the supported ones. */
  uint8_t range;
  /** Measured interval between FIFO words. */
  struct pbl_sensor_rate rate;
  /** FIFO words reported since the last read timed by the INT1 interrupt. */
  uint32_t rate_frames;
  /** Time of the last INT1 interrupt, in microseconds of uptime. */
  uint64_t int1_time_us;
  /** @ref int1_time_us is yet to be used. */
  bool int1_time_valid;
  /** A FIFO drain stopped for lack of a buffer. */
  bool drain_pending;
  /** A stream recovery waits for a buffer to finish draining the FIFO. */
  bool recovery_deferred;
  /** Watchdog timer detecting a stalled INT1 stream. */
  struct pbl_wallclock_work int1_wdt_timer;
  /** Time of the last FIFO read. */
  uint64_t last_fifo_read_tick;
  /** Expected INT1 period in milliseconds. */
  uint32_t int1_period_ms;
  /** Number of stream recoveries performed. */
  uint32_t num_recoveries;
  /** Number of INT1 interrupts taken. */
  uint32_t num_int1_irqs;
  /** Current wake-up (shake) threshold register value. */
  uint8_t wk_ths_curr;
  /** Wake-up (shake) threshold requested, in mm/s². */
  int32_t wk_ths_mm_s2;
  /** Consecutive watchdog passes with INT1 stuck high in shake-only mode. */
  uint8_t shake_stuck_passes;
  /** A stream recovery is queued. */
  bool recovery_pending;
  /** Wake-up condition currently asserted, to report a shake once per assertion. */
  bool wu_active;
  /** The INT1 servicing pass was requeued while the pad stayed high. */
  bool int1_requeued;
};

/** @brief LSM6DSO accelerometer and gyroscope. */
struct pbl_lsm6dso {
  /** Sensor, child of the I2C bus. */
  struct pbl_sensor sensor;
  /** Driver state. */
  struct pbl_lsm6dso_state *state;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** INT1 interrupt line. */
  struct pbl_irq_spec int1;
  /** INT1 input, to read back the pad level. */
  struct pbl_gpio int1_in;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_sensor_ops pbl_lsm6dso_ops;
extern const struct pbl_sensor_chan pbl_lsm6dso_chans[LSM6DSO_NUM_CHANS];
/** @endcond */

/**
 * @brief Define an LSM6DSO.
 *
 * Only one instance is supported.
 *
 * @param sym Symbol of the instance, a struct pbl_sensor.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param _mount Mounting, from PBL_SENSOR_MOUNT_MATRIX().
 * @param ... Designated initializers of the remaining fields: @c int1 and @c int1_in.
 */
#define PBL_LSM6DSO_DEFINE(sym, _bus, _addr, _mount, ...)                                        \
  PBL_SENSOR_STREAM_STATE_DEFINE(                                                                \
      sym, LSM6DSO_NUM_BUFS,                                                                     \
      LSM6DSO_FIFO_READ_OFFSET + LSM6DSO_FIFO_SIZE * LSM6DSO_FIFO_WORD_SIZE_BYTES);              \
  static struct pbl_lsm6dso_state sym##_lsm6dso_state;                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_lsm6dso, struct pbl_sensor, sensor) = {                    \
    .sensor = PBL_SENSOR_INIT(sym, "lsm6dso", &(_bus)->dev, &pbl_lsm6dso_ops, pbl_lsm6dso_chans, \
                              PBL_BIT(PBL_SENSOR_EVENT_SHAKE), _mount),                          \
    .state = &sym##_lsm6dso_state,                                                               \
    .i2c = PBL_I2C_DEV(_bus, _addr),                                                             \
    __VA_ARGS__,                                                                                 \
  }

/** @} */
