/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/sensor.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/work.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

/**
 * @defgroup drivers_sensor_driver Sensor drivers
 * @ingroup drivers_sensor
 * @brief Interface for sensor drivers.
 *
 * A driver embeds a struct pbl_sensor in its instance, sets it up with
 * PBL_SENSOR_STATE_DEFINE() or PBL_SENSOR_STREAM_STATE_DEFINE() and PBL_SENSOR_INIT(), and
 * implements the struct pbl_sensor_ops the class calls.
 * @{
 */

/**
 * @brief Mounting of a sensor in the device.
 *
 * Device axis @c i is sensor axis @c map[i] times @c dir[i].
 */
struct pbl_sensor_mount {
  /** Sensor axis feeding each device axis. */
  uint8_t map[3];
  /** Direction of each device axis, 1 or -1. */
  int8_t dir[3];
};

/** @cond INTERNAL_HIDDEN */
#define PBL_SENSOR_MOUNT_COL_(x, y, z) ((x) != 0 ? 0 : (y) != 0 ? 1 : 2)
#define PBL_SENSOR_MOUNT_ONE_(a, b, c) ((a) * (a) + (b) * (b) + (c) * (c) == 1)
/* 0, or a build error unless every row and column has a single 1 or -1. */
#define PBL_SENSOR_MOUNT_CHECK_(xx, xy, xz, yx, yy, yz, zx, zy, zz)                           \
  (0 * sizeof(char[(PBL_SENSOR_MOUNT_ONE_(xx, xy, xz) && PBL_SENSOR_MOUNT_ONE_(yx, yy, yz) && \
                    PBL_SENSOR_MOUNT_ONE_(zx, zy, zz) && PBL_SENSOR_MOUNT_ONE_(xx, yx, zx) && \
                    PBL_SENSOR_MOUNT_ONE_(xy, yy, zy) && PBL_SENSOR_MOUNT_ONE_(xz, yz, zz))   \
                       ? 1                                                                    \
                       : -1]))
/** @endcond */

/**
 * @brief Initializer for a struct pbl_sensor_mount, from the rows of a mount matrix.
 *
 * With devicetree, the rows come from the node's mount-matrix property. Only matrices swapping and
 * flipping axes are supported, with a single 1 or -1 in every row and column: anything else fails
 * the build.
 */
#define PBL_SENSOR_MOUNT_MATRIX(xx, xy, xz, yx, yy, yz, zx, zy, zz)             \
  {                                                                             \
    .map =                                                                      \
        {PBL_SENSOR_MOUNT_COL_(xx, xy, xz) +                                    \
             PBL_SENSOR_MOUNT_CHECK_(xx, xy, xz, yx, yy, yz, zx, zy, zz),       \
         PBL_SENSOR_MOUNT_COL_(yx, yy, yz), PBL_SENSOR_MOUNT_COL_(zx, zy, zz)}, \
    .dir = {(xx) + (xy) + (xz), (yx) + (yy) + (yz), (zx) + (zy) + (zz)},        \
  }

/** @brief Identity mounting, for sensors aligned with the device or without vector types. */
#define PBL_SENSOR_MOUNT_IDENTITY PBL_SENSOR_MOUNT_MATRIX(1, 0, 0, 0, 1, 0, 0, 0, 1)

/**
 * @brief Driver operations.
 *
 * Called with the device lock held, only for the types and events the device declares. See the
 * class functions for their semantics.
 */
struct pbl_sensor_ops {
  /** Optional. Bring the hardware up. Returns 0, -ENODEV if the part does not answer, or a
   * negative errno. */
  int (*init)(const struct pbl_sensor *sensor);
  /** Fill @p frame with the latest values of @p type, and maybe other types it measures. */
  int (*read)(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
              struct pbl_sensor_frame *frame);
  /** Optional. Set an attribute, writing back the value applied. */
  int (*attr_set)(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                  enum pbl_sensor_attr attr, int32_t *val);
  /** Optional. Get an attribute. */
  int (*attr_get)(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                  enum pbl_sensor_attr attr, int32_t *val);
  /** Optional. Enable or disable the detection of an event. */
  int (*set_event)(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type, bool on);
  /** Optional. Set an event attribute, writing back the value applied. */
  int (*event_attr_set)(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                        enum pbl_sensor_event_attr attr, int32_t *val);
  /** Optional. Get an event attribute. */
  int (*event_attr_get)(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                        enum pbl_sensor_event_attr attr, int32_t *val);
  /** Optional. Get the values an attribute takes; they stay valid. */
  int (*attr_get_avail)(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, struct pbl_sensor_attr_avail *avail);
  /** Optional. Report the frames queued in the hardware. */
  int (*flush)(const struct pbl_sensor *sensor);
  /** Optional. A batch buffer is free again after pbl_sensor_buf_alloc() found none: read what
   * was left queued in the hardware. Called from the high priority system work queue. */
  void (*buf_ready)(const struct pbl_sensor *sensor);
};

/** @cond INTERNAL_HIDDEN */
struct pbl_sensor_buf {
  struct pbl_sensor_batch batch;
  uint32_t seq;
  uint8_t owner;
};

#define PBL_SENSOR_EVENT_QUEUE_SIZE 4U

#define PBL_SENSOR_BUF_ALIGN PBL_MAX(PBL_DCACHE_LINE_SIZE, alignof(max_align_t))
#define PBL_SENSOR_BUF_ROUND_UP(size) \
  ((((size) + PBL_SENSOR_BUF_ALIGN - 1U) / PBL_SENSOR_BUF_ALIGN) * PBL_SENSOR_BUF_ALIGN)
/** @endcond */

/** @brief Class runtime state. */
struct pbl_sensor_state {
  /** Device lock. */
  struct pbl_mutex lock;
  /** @cond INTERNAL_HIDDEN */
  const struct pbl_sensor *sensor;
  const struct pbl_sensor_listener *listener;
  uint32_t events;
  struct pbl_sensor_buf *bufs;
  uint8_t *data;
  uint8_t num_bufs;
  uint16_t buf_size;
  uint32_t seq;
  bool starved;
  struct pbl_sensor_event evq[PBL_SENSOR_EVENT_QUEUE_SIZE];
  uint8_t evq_first;
  uint8_t evq_num;
  struct pbl_work work;
  /** @endcond */
};

/** @brief A sensor. */
struct pbl_sensor {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_sensor_ops *ops;
  /** Runtime state. */
  struct pbl_sensor_state *state;
  /** Channels measured; their scale is the one at the default range. */
  const struct pbl_sensor_chan *chans;
  /** Number of channels. */
  uint8_t num_chans;
  /** Events detected, a bit per enum pbl_sensor_event_type. */
  uint8_t events;
  /** Mounting in the device. */
  struct pbl_sensor_mount mount;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_sensor_class;
int pbl_sensor_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the class state of sensor @p sym, without batch buffers, for sensors that are
 * only read.
 *
 * @param sym Symbol of the sensor instance.
 */
#define PBL_SENSOR_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);      \
  static struct pbl_sensor_state sym##_sensor_state = {.lock = PBL_MUTEX_INITIALIZER}

/**
 * @brief Define the class state of streaming sensor @p sym, with its batch buffers.
 *
 * @param sym Symbol of the sensor instance.
 * @param _num_bufs Number of buffers, at least 1, up to 32.
 * @param _buf_size Size of each buffer in bytes.
 */
#define PBL_SENSOR_STREAM_STATE_DEFINE(sym, _num_bufs, _buf_size)                                 \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                   \
  static uint8_t sym##_sensor_data[(_num_bufs) * PBL_SENSOR_BUF_ROUND_UP(_buf_size)] PBL_ALIGNED( \
      PBL_SENSOR_BUF_ALIGN);                                                                      \
  static struct pbl_sensor_buf sym##_sensor_bufs[(_num_bufs)];                                    \
  static struct pbl_sensor_state sym##_sensor_state = {                                           \
    .lock = PBL_MUTEX_INITIALIZER,                                                                \
    .bufs = sym##_sensor_bufs,                                                                    \
    .data = sym##_sensor_data,                                                                    \
    .num_bufs = (_num_bufs),                                                                      \
    .buf_size = PBL_SENSOR_BUF_ROUND_UP(_buf_size),                                               \
  }

/**
 * @brief Initializer for the struct pbl_sensor of sensor @p sym.
 *
 * @param sym Symbol of the sensor instance, with its state defined by PBL_SENSOR_STATE_DEFINE()
 *            or PBL_SENSOR_STREAM_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, such as the I2C bus, or NULL.
 * @param _ops Driver operations.
 * @param _chans Channels measured, an array of struct pbl_sensor_chan.
 * @param _events Events detected, PBL_BIT() of each enum pbl_sensor_event_type.
 * @param ... Mounting, a struct pbl_sensor_mount initializer such as PBL_SENSOR_MOUNT_MATRIX().
 */
#define PBL_SENSOR_INIT(sym, _name, _parent, _ops, _chans, _events, ...)                       \
  {                                                                                            \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_sensor_dev_init, _parent, &pbl_sensor_class), \
    .ops = (_ops),                                                                             \
    .state = &sym##_sensor_state,                                                              \
    .chans = (_chans),                                                                         \
    .num_chans = PBL_ARRAY_SIZE(_chans),                                                       \
    .events = (_events),                                                                       \
    .mount = __VA_ARGS__,                                                                      \
  }

/**
 * @brief Take the device lock.
 *
 * Recursive. Taken around what a driver does outside of its operations.
 *
 * @param sensor Sensor.
 */
void pbl_sensor_lock(const struct pbl_sensor *sensor);
/**
 * @brief Release the device lock.
 *
 * @param sensor Sensor.
 */
void pbl_sensor_unlock(const struct pbl_sensor *sensor);

/**
 * @brief Get a free batch buffer.
 *
 * Callable from any context.
 *
 * @param sensor Sensor.
 * @param[out] size Size of the buffer in bytes, or NULL.
 * @return Buffer data, DMA-safe and aligned for any type, or NULL if every buffer is in use: the
 *         buf_ready operation then tells when one is free.
 */
uint8_t *pbl_sensor_buf_alloc(const struct pbl_sensor *sensor, uint16_t *size);

/**
 * @brief Give back a buffer from pbl_sensor_buf_alloc() without reporting it.
 *
 * Callable from any context.
 *
 * @param sensor Sensor.
 * @param data Buffer data, or a pointer into it.
 */
void pbl_sensor_buf_free(const struct pbl_sensor *sensor, const uint8_t *data);

/**
 * @brief Report a batch to the listener.
 *
 * Callable from any context, ISRs included. The batch data is in a buffer from
 * pbl_sensor_buf_alloc(), which the class takes back. Batches reach the listener in the order
 * they are reported, from the high priority system work queue.
 *
 * @param sensor Sensor.
 * @param batch Batch, copied.
 */
void pbl_sensor_report(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch);

/**
 * @brief Report an event to the listener.
 *
 * Callable from any context, ISRs included. Dropped unless detection of that event
 * type is enabled. The axis modifier is in the sensor frame. Events reach the listener from the
 * high priority system work queue; those it has not caught up with are dropped past a few.
 *
 * @param sensor Sensor.
 * @param event Event, copied.
 */
void pbl_sensor_report_event(const struct pbl_sensor *sensor, const struct pbl_sensor_event *event);

/**
 * @brief Convert a report latency to the frames a driver queues before reporting them.
 *
 * @param latency_us Report latency in microseconds, or #PBL_SENSOR_LATENCY_NONE.
 * @param interval_us Sampling interval in microseconds.
 * @param max Most frames the driver queues.
 * @return 0 for no batches, otherwise the closest from 1 to @p max.
 */
static inline uint16_t pbl_sensor_latency_to_frames(int32_t latency_us, uint32_t interval_us,
                                                    uint16_t max) {
  uint32_t frames;

  if (latency_us < 0) {
    return 0U;
  }

  frames = (interval_us == 0U) ? 1U : ((uint32_t)latency_us + interval_us / 2U) / interval_us;

  return (uint16_t)PBL_CLAMP(frames, 1U, max);
}

/** @brief Sampling interval of a sensor, as measured from the time of its frames. */
struct pbl_sensor_rate {
  /** Interval in microseconds. */
  uint32_t interval_us;
  /** @cond INTERNAL_HIDDEN */
  uint32_t nominal_us;
  uint64_t last_us;
  /** @endcond */
};

/**
 * @brief Start measuring a sampling interval over, from the nominal one.
 *
 * Called when the sampling frequency changes or frames are lost.
 *
 * @param[out] rate Measurement.
 * @param nominal_us Interval the part is set to, in microseconds.
 */
void pbl_sensor_rate_reset(struct pbl_sensor_rate *rate, uint32_t nominal_us);

/**
 * @brief Take the time of a frame into the measurement of a sampling interval.
 *
 * Called with times taken in the interrupt of the part. Intervals far from the nominal one
 * are left out.
 *
 * @param rate Measurement.
 * @param timestamp_us Time of the frame, in microseconds of uptime.
 * @param frames Frames sampled since the previous call, this one included.
 * @return Interval in microseconds.
 */
uint32_t pbl_sensor_rate_update(struct pbl_sensor_rate *rate, uint64_t timestamp_us,
                                uint32_t frames);

/** @} */
