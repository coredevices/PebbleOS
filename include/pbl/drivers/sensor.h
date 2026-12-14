/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/kernel/compiler.h>

/**
 * @defgroup drivers_sensor Sensor
 * @ingroup drivers
 * @brief Sensor class: accelerometers, gyroscopes, magnetometers, temperature, pressure and
 * ambient light sensors, and optical front ends.
 *
 * A sensor is a struct pbl_sensor device measuring one or more channel types, e.g. an IMU
 * measuring acceleration, angular velocity and temperature. Drivers do not convert their data:
 * they hand over frames as the hardware produced them, together with channel descriptors saying
 * where each channel is in a frame, how it is encoded and how it scales to the SI unit of its
 * type.
 *
 * | Type                    | Modifiers                              | SI unit |
 * | ----------------------- | -------------------------------------- | ------- |
 * | #PBL_SENSOR_ACCEL       | X, Y, Z                                | m/s²    |
 * | #PBL_SENSOR_ANGL_VEL    | X, Y, Z                                | rad/s   |
 * | #PBL_SENSOR_MAGN        | X, Y, Z                                | T       |
 * | #PBL_SENSOR_TEMP        | none, TEMP_AMBIENT, TEMP_OBJECT        | °C      |
 * | #PBL_SENSOR_PRESSURE    | none                                   | Pa      |
 * | #PBL_SENSOR_INTENSITY   | none, LIGHT_GREEN, LIGHT_RED, LIGHT_IR | A       |
 * | #PBL_SENSOR_PROXIMITY   | none                                   | A       |
 * | #PBL_SENSOR_ILLUMINANCE | none                                   | lx      |
 *
 * An optical front end lights LEDs and measures the light coming back on photodiodes, as their
 * photocurrent: an intensity channel for each LED color it lights and photodiode it samples,
 * modified by the color, or without modifier for the ambient light, measured with no LED lit,
 * and a proximity channel for the light it measures to detect what is in front of it, such as a
 * wrist. Its LED currents and receiver gains are attributes of each channel.
 *
 * An ambient light sensor measures illuminance, the light falling on it weighted as the eye sees
 * it. Its scale covers the optical path in front of the part, such as a cover glass or a display,
 * so it comes from the board when the board calibrates it, and from the datasheet otherwise.
 *
 * A channel is a type, a modifier and an index, a struct pbl_sensor_chan_spec. Vector types have
 * a channel per axis; scalar types have one without modifier, or one per modifier when a sensor
 * measures the type several ways, as an infrared thermometer measuring the ambient and the object
 * temperature. The index tells apart channels of the same type and modifier, and is usually 0.
 * #PBL_SENSOR_MOD_NONE selects the whole vector of a vector type, or the plain channel of a
 * scalar type; any other modifier selects that channel alone.
 *
 * Values come in the SI unit of their type times a multiplier the caller picks, a power of ten:
 * 1000 gives mm/s², m°C or mPa. They are rounded to the nearest, and saturate at the limits of an
 * int32_t, which reads and decodes tell with -ERANGE. pbl_sensor_read() and pbl_sensor_decode()
 * give them with the board's mount matrix applied to vectors, in the device frame.
 * pbl_sensor_decode_raw() gives the raw values of frames instead, in the sensor frame, for
 * processing before pbl_sensor_convert() takes them to SI units; pbl_sensor_mount_apply() then
 * moves vectors to the device frame, with the matrix pbl_sensor_get_mount_matrix() publishes.
 *
 * A sensor has one mount matrix. A part whose types do not share axes, as a magnetometer die
 * turned with respect to the accelerometer one, describes them all in the axes of one of them:
 * the channel modifiers name the axis in that frame, and a negative scale flips it.
 *
 * pbl_sensor_get_chans() lists the channels of a sensor. pbl_sensor_read() returns the latest
 * values of one: a fresh conversion, or the latest frame when the sensor is streaming. A sensor
 * streams while it has a sampling frequency and a report latency, both attributes: it reports
 * batches of frames to the listener its consumer registered with pbl_sensor_set_listener(), no
 * later than the latency after sampling them, and pbl_sensor_flush() asks for what it has queued
 * right away. It also reports events such as shakes, once enabled with pbl_sensor_set_event().
 * pbl_sensor_attr_get_avail() tells the values an attribute takes.
 *
 * A sensor has one consumer: its listener, and the one setting its attributes. Several users of
 * one sensor share it through a service that owns it.
 *
 * Batches live in buffers owned by the class, sized by the driver and DMA-safe, so a driver can
 * read a hardware FIFO straight into one, from its interrupt if its bus allows, and report it
 * with pbl_sensor_report() from any context. Frames the offsets and stride of a batch cannot
 * describe, as the tagged words of a FIFO shared by types sampled at different rates, are found
 * by a function the driver gives with the batch; their conversion stays the same. The listener
 * runs on the high priority system work queue, without the device lock, so it may take locks of
 * its own and call back into the device. Once it returns the buffer goes back to the driver,
 * unless the listener kept it with pbl_sensor_hold() to work on it later.
 *
 * @code{.c}
 * int32_t millicelsius;
 *
 * if (pbl_sensor_read(DIE_TEMP, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP), 1000, &millicelsius,
 *                     nullptr) == 0) {
 *   ...
 * }
 * @endcode
 *
 * Streaming:
 *
 * @code{.c}
 * static void prv_batch(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch,
 *                       void *user_data) {
 *   int32_t mm_s2[3];
 *
 *   for (uint16_t i = 0U; i < pbl_sensor_num_frames(batch, PBL_SENSOR_ACCEL); i++) {
 *     if (pbl_sensor_decode(sensor, batch, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), 1000, i, 1U,
 *                           mm_s2) > 0) {
 *       ...
 *     }
 *   }
 * }
 *
 * static const struct pbl_sensor_listener s_listener = {.batch = prv_batch};
 *
 * int32_t mhz = 25000;
 * int32_t latency_us = 1000000;
 *
 * pbl_sensor_set_listener(ACCEL, &s_listener);
 * pbl_sensor_attr_set(ACCEL, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), PBL_SENSOR_ATTR_SAMPLING_FREQUENCY,
 * &mhz); pbl_sensor_attr_set(ACCEL, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL),
 * PBL_SENSOR_ATTR_REPORT_LATENCY, &latency_us);
 * @endcode
 * @{
 */

/** @brief Channel type. */
enum pbl_sensor_type {
  /** Acceleration, in m/s². */
  PBL_SENSOR_ACCEL,
  /** Angular velocity, in rad/s. */
  PBL_SENSOR_ANGL_VEL,
  /** Magnetic field, in T. */
  PBL_SENSOR_MAGN,
  /** Temperature, in °C. */
  PBL_SENSOR_TEMP,
  /** Pressure, in Pa. */
  PBL_SENSOR_PRESSURE,
  /** Light on a photodiode, as its photocurrent, in A. */
  PBL_SENSOR_INTENSITY,
  /** Light measured to detect what is in front of the sensor, as photocurrent, in A. */
  PBL_SENSOR_PROXIMITY,
  /** Illuminance, in lx. */
  PBL_SENSOR_ILLUMINANCE,
  /** Number of channel types. */
  PBL_SENSOR_TYPE_COUNT,
};

/** @brief Channel modifier, refining what a channel of a type measures. */
enum pbl_sensor_mod {
  /** None, for scalar types. */
  PBL_SENSOR_MOD_NONE,
  /** X axis; in the device frame, toward the right of the device. */
  PBL_SENSOR_MOD_X,
  /** Y axis; in the device frame, toward the top of the device. */
  PBL_SENSOR_MOD_Y,
  /** Z axis; in the device frame, out of the display. */
  PBL_SENSOR_MOD_Z,
  /** Ambient temperature, next to an object temperature. */
  PBL_SENSOR_MOD_TEMP_AMBIENT,
  /** Temperature of an object, as measured by infrared thermometers. */
  PBL_SENSOR_MOD_TEMP_OBJECT,
  /** Light of a green LED, around 525 nm. */
  PBL_SENSOR_MOD_LIGHT_GREEN,
  /** Light of a red LED, around 660 nm. */
  PBL_SENSOR_MOD_LIGHT_RED,
  /** Light of an infrared LED, around 940 nm. */
  PBL_SENSOR_MOD_LIGHT_IR,
};

/** @brief A channel of a sensor. */
struct pbl_sensor_chan_spec {
  /** Type, an enum pbl_sensor_type. */
  uint8_t type;
  /** Modifier, an enum pbl_sensor_mod: #PBL_SENSOR_MOD_NONE for a whole vector. */
  uint8_t mod;
  /** Index among the channels of the same type and modifier, usually 0. */
  uint8_t idx;
};

/**
 * @brief A struct pbl_sensor_chan_spec: a type, then optionally a modifier and an index.
 *
 * E.g. <tt>PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL)</tt> for the acceleration vector, or
 * <tt>PBL_SENSOR_SPEC(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_TEMP_OBJECT)</tt>.
 */
#define PBL_SENSOR_SPEC(...) ((struct pbl_sensor_chan_spec){__VA_ARGS__})

/** @brief Encoding of a channel in a frame. */
enum pbl_sensor_format {
  /** Signed 8 bits. */
  PBL_SENSOR_FMT_S8,
  /** Signed 16 bits, little-endian. */
  PBL_SENSOR_FMT_S16_LE,
  /** Signed 16 bits, big-endian. */
  PBL_SENSOR_FMT_S16_BE,
  /** Unsigned 16 bits, little-endian. */
  PBL_SENSOR_FMT_U16_LE,
  /** Unsigned 16 bits, big-endian. */
  PBL_SENSOR_FMT_U16_BE,
  /** Signed 24 bits, little-endian. */
  PBL_SENSOR_FMT_S24_LE,
  /** Unsigned 24 bits, little-endian. */
  PBL_SENSOR_FMT_U24_LE,
  /** Signed 32 bits, little-endian. */
  PBL_SENSOR_FMT_S32_LE,
};

/**
 * @brief Channel descriptor: where a channel is in a frame and how to decode it.
 *
 * The value in the SI unit of the type is
 * <tt>(raw * scale_num / scale_den + bias) * 10^scale_exp</tt>, computed in 64 bits: the exponent
 * sets the resolution the scale and bias are expressed at, e.g. -6 for µm/s². A driver whose
 * conversion is not linear applies the compensation itself and stores the compensated value in the
 * frame with a fixed scale.
 */
struct pbl_sensor_chan {
  /** Type, an enum pbl_sensor_type. */
  uint8_t type;
  /** Modifier, an enum pbl_sensor_mod; axes are in the sensor frame. */
  uint8_t mod;
  /** Index among the channels of the same type and modifier. */
  uint8_t idx;
  /** Byte offset in the frame. */
  uint8_t offset;
  /** Encoding, an enum pbl_sensor_format. */
  uint8_t format;
  /** Decimal exponent of the scale and bias, from -9 to 9. */
  int8_t scale_exp;
  /** Scale numerator. */
  int32_t scale_num;
  /** Scale denominator, above 0. */
  int32_t scale_den;
  /** Offset added after scaling, in units of 10^scale_exp. */
  int32_t bias;
};

/**
 * @brief Initializer for a struct pbl_sensor_chan.
 *
 * @param _type Type.
 * @param _mod Modifier, axes in the sensor frame.
 * @param _offset Byte offset in the frame.
 * @param _format Encoding.
 * @param _num Scale numerator.
 * @param _den Scale denominator, above 0, checked at build time.
 * @param _exp Decimal exponent of the scale and bias, from -9 to 9, checked at build time.
 * @param _bias Offset added after scaling, in units of 10^_exp.
 * @param ... Optional, more designated initializers, such as <tt>.idx = 1</tt>.
 */
#define PBL_SENSOR_CHAN(_type, _mod, _offset, _format, _num, _den, _exp, _bias, ...)         \
  {.type = (_type),                                                                          \
   .mod = (_mod),                                                                            \
   .offset = (_offset),                                                                      \
   .format = (_format),                                                                      \
   .scale_exp = (int8_t)((_exp) + 0 * sizeof(char[((_exp) >= -9 && (_exp) <= 9) ? 1 : -1])), \
   .scale_num = (_num),                                                                      \
   .scale_den = (_den) + 0 * sizeof(char[((_den) > 0) ? 1 : -1]),                            \
   .bias = (_bias),                                                                          \
   __VA_ARGS__}

struct pbl_sensor_batch;

/**
 * @brief Find the next frame of a batch holding the channels of a type.
 *
 * Given by a driver with batches whose frames the offsets and stride cannot describe. Channel
 * offsets count from the frame it returns.
 *
 * @param batch Batch.
 * @param type Type, an enum pbl_sensor_type.
 * @param[in,out] pos Where to look from, in bytes from the start of the batch data: 0 at first,
 *                    updated past the frame returned.
 * @param[out] timestamp_us Time of the frame, in microseconds of uptime.
 * @return The frame, or NULL if the batch has no more of them.
 */
typedef const uint8_t *(*pbl_sensor_next_frame_t)(const struct pbl_sensor_batch *batch,
                                                  uint8_t type, uint16_t *pos,
                                                  uint64_t *timestamp_us);

/**
 * @brief Batch of frames, oldest first.
 *
 * Every frame holds the same channels at the same offsets, a stride apart, unless the driver
 * gives a function finding them: then frames may hold different channels, come at different
 * rates and carry their own time.
 */
struct pbl_sensor_batch {
  /** First frame, in a buffer from pbl_sensor_buf_alloc(). */
  const uint8_t *data;
  /** Channels of each frame. */
  const struct pbl_sensor_chan *chans;
  /** Number of channels. */
  uint8_t num_chans;
  /** Bytes from one frame to the next. */
  uint8_t stride;
  /** Number of frames; unused with @c next_frame. */
  uint16_t num_frames;
  /** Time of the last frame, in microseconds of uptime. */
  uint64_t timestamp_us;
  /** Interval between frames, in microseconds: the one measured, when the driver measures it. */
  uint32_t interval_us;
  /** Size of the data in bytes, for @c next_frame. */
  uint16_t size;
  /** Optional. Finds the frames, instead of the stride. */
  pbl_sensor_next_frame_t next_frame;
};

/** @brief Largest frame a driver returns from a read. */
#define PBL_SENSOR_FRAME_MAX 24U

/** @brief A single frame, as returned by the driver read operation. */
struct pbl_sensor_frame {
  /** Frame data. */
  uint8_t data[PBL_SENSOR_FRAME_MAX];
  /** Channels of the frame. */
  const struct pbl_sensor_chan *chans;
  /** Number of channels. */
  uint8_t num_chans;
  /** Time of the frame, in microseconds of uptime. */
  uint64_t timestamp_us;
};

/** @brief Report latency reporting no batches. */
#define PBL_SENSOR_LATENCY_NONE (-1)

/**
 * @brief Attribute.
 *
 * Set and read per channel. An attribute of a type, as the sampling frequency, applies to all
 * the channels of the type, whatever the modifier and index; a driver applying an attribute to
 * the whole device, as the report latency of a FIFO shared by all its channels, ignores the type
 * too.
 */
enum pbl_sensor_attr {
  /**
   * Sampling frequency in millihertz. The driver selects the lowest supported frequency equal to
   * or higher than the requested one, saturating at the highest it supports, and reports the
   * frames sampled at the previous one first. 0 stops sampling, except what enabled events need.
   */
  PBL_SENSOR_ATTR_SAMPLING_FREQUENCY,
  /**
   * Report latency, the longest the driver holds frames before reporting them, in microseconds:
   * #PBL_SENSOR_LATENCY_NONE reports no batches, the default, 0 reports every frame as soon as
   * it is acquired, and more lets the driver queue frames that long, an upper bound it can use to
   * save power. The driver keeps to it when the sampling frequency changes, and selects the
   * closest it supports, a whole number of frames, once a sampling frequency is set. Drivers
   * without a FIFO report every frame.
   */
  PBL_SENSOR_ATTR_REPORT_LATENCY,
  /** Read-only. Most frames the driver reports in a batch, the depth of its FIFO. */
  PBL_SENSOR_ATTR_BATCH_MAX,
  /**
   * Range, the largest magnitude measured, in the SI unit of the type times 1000, e.g. mm/s².
   * The driver selects the smallest range it supports holding the requested one, saturating at
   * the largest, and reports the frames measured at the previous one first.
   */
  PBL_SENSOR_ATTR_RANGE,
  /**
   * Of a channel. 1 to sample the channel while streaming, 0 not to, for a sensor whose frames
   * hold the channels it samples. Applies from the next frame.
   */
  PBL_SENSOR_ATTR_ENABLE,
  /**
   * Of a channel. Current of the LED lit for the channel, in microamperes, shared by the
   * channels measuring the same LED. The driver selects the highest current it supports up to
   * the requested one, and applies it from the next frame.
   */
  PBL_SENSOR_ATTR_LED_CURRENT,
  /**
   * Of a channel. Gain of the transimpedance amplifier of the photodiode, in ohms. The driver
   * selects the highest gain it supports up to the requested one, and applies it from the next
   * frame: batches carry the channel scale in effect.
   */
  PBL_SENSOR_ATTR_TIA_RESISTANCE,
  /** Number of attributes. */
  PBL_SENSOR_ATTR_COUNT,
};

/** @brief How the values an attribute takes are given. */
enum pbl_sensor_avail_kind {
  /** Each of the values. */
  PBL_SENSOR_AVAIL_LIST,
  /** Three values: the smallest, the step and the largest. */
  PBL_SENSOR_AVAIL_RANGE,
};

/** @brief Values an attribute takes. */
struct pbl_sensor_attr_avail {
  /** An enum pbl_sensor_avail_kind. */
  uint8_t kind;
  /** Number of values. */
  uint8_t num;
  /** Values, in the unit of the attribute, ascending. */
  const int32_t *vals;
};

/** @brief Event type. */
enum pbl_sensor_event_type {
  /** Shake, a motion above #PBL_SENSOR_EVENT_ATTR_THRESHOLD. */
  PBL_SENSOR_EVENT_SHAKE,
  /** Double tap on the device body. */
  PBL_SENSOR_EVENT_DOUBLE_TAP,
  /** Number of event types. */
  PBL_SENSOR_EVENT_COUNT,
};

/**
 * @brief Event attribute.
 *
 * Set and read per event type, whether its detection is enabled or not.
 */
enum pbl_sensor_event_attr {
  /**
   * Threshold the event triggers above, in the SI unit of the measured type times 1000, e.g.
   * mm/s² for a shake. The driver applies the lowest supported threshold not below the request,
   * or the highest supported one if none is, and writes it back.
   */
  PBL_SENSOR_EVENT_ATTR_THRESHOLD,
};

/** @brief Event. */
struct pbl_sensor_event {
  /** Type. */
  enum pbl_sensor_event_type type;
  /** Axis it was detected on, an axis modifier: in the sensor frame from the driver, the device
   * frame to listeners. */
  enum pbl_sensor_mod mod;
  /** Direction along the axis, 1 or -1. */
  int8_t direction;
  /** Time it was detected, in microseconds of uptime. */
  uint64_t timestamp_us;
};

struct pbl_sensor;

/**
 * @brief Consumer of a sensor's batches and events.
 *
 * Called from the high priority system work queue, without the device lock. Batches and events
 * are only valid for the duration of the call, unless held with pbl_sensor_hold().
 */
struct pbl_sensor_listener {
  /** Optional. New batch. */
  void (*batch)(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch,
                void *user_data);
  /** Optional. Detected event, in the device frame. */
  void (*event)(const struct pbl_sensor *sensor, const struct pbl_sensor_event *event,
                void *user_data);
  /** Data passed to the callbacks. */
  void *user_data;
};

/** @brief The board's accelerometer, which may also measure angular rate. */
extern const struct pbl_sensor *const ACCEL;

/** @brief The board's ambient light sensor. */
extern const struct pbl_sensor *const ALS;

/** @brief The board's magnetometer. */
extern const struct pbl_sensor *const MAG;

/** @brief The board's die temperature sensor. */
extern const struct pbl_sensor *const DIE_TEMP;

/** @brief The board's barometric pressure sensor. */
extern const struct pbl_sensor *const PRESSURE;

/** @brief The board's optical front end, for heart rate (photoplethysmography). */
extern const struct pbl_sensor *const PPG;

/**
 * @brief Iterate over the sensors.
 *
 * @param prev Sensor returned by the previous call, or NULL for the first one.
 * @return Next sensor, or NULL after the last one.
 */
const struct pbl_sensor *pbl_sensor_next(const struct pbl_sensor *prev);

/**
 * @brief Check whether a sensor is ready to be used.
 *
 * @param sensor Sensor.
 * @return True if it is.
 */
bool pbl_sensor_is_ready(const struct pbl_sensor *sensor);

/**
 * @brief Get the name of a sensor.
 *
 * @param sensor Sensor.
 * @return Name.
 */
const char *pbl_sensor_get_name(const struct pbl_sensor *sensor);

/**
 * @brief Get the number of values of a channel: 3 for a whole vector, 1 otherwise.
 *
 * @param spec Channel.
 * @return Number of values.
 */
static inline uint8_t pbl_sensor_num_values(struct pbl_sensor_chan_spec spec) {
  if (spec.mod != PBL_SENSOR_MOD_NONE) {
    return 1U;
  }

  switch (spec.type) {
    case PBL_SENSOR_ACCEL:
    case PBL_SENSOR_ANGL_VEL:
    case PBL_SENSOR_MAGN:
      return 3U;
    default:
      return 1U;
  }
}

/**
 * @brief Check whether a sensor measures a type.
 *
 * @param sensor Sensor.
 * @param type Type.
 * @return True if it does.
 */
bool pbl_sensor_has_type(const struct pbl_sensor *sensor, enum pbl_sensor_type type);

/**
 * @brief Get the channels of a sensor.
 *
 * Their scale is the one at the default range: batches carry the one in effect.
 *
 * @param sensor Sensor.
 * @param[out] num Number of channels.
 * @return Channels.
 */
const struct pbl_sensor_chan *pbl_sensor_get_chans(const struct pbl_sensor *sensor, uint8_t *num);

/**
 * @brief Check whether a sensor detects an event.
 *
 * @param sensor Sensor.
 * @param type Event type.
 * @return True if it does.
 */
bool pbl_sensor_has_event(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type);

/**
 * @brief Get the number of frames of a batch holding the channels of a type.
 *
 * @param batch Batch.
 * @param type Type.
 * @return Number of frames.
 */
uint16_t pbl_sensor_num_frames(const struct pbl_sensor_batch *batch, enum pbl_sensor_type type);

/**
 * @brief Get the time of a frame of a batch.
 *
 * @param batch Batch.
 * @param type Type the frame is counted among.
 * @param i Frame index, below pbl_sensor_num_frames().
 * @return Time of the frame, in microseconds of uptime.
 */
uint64_t pbl_sensor_frame_time(const struct pbl_sensor_batch *batch, enum pbl_sensor_type type,
                               uint16_t i);

/**
 * @brief Read the latest values of a channel.
 *
 * Runs a conversion if the sensor is not sampling, which may sleep the caller.
 *
 * @param sensor Sensor.
 * @param spec Channel.
 * @param scale Multiplier of the SI unit, a power of ten up to 10^9.
 * @param[out] val Values, pbl_sensor_num_values() of them, axes in the device frame.
 * @param[out] timestamp_us Time of the values in microseconds of uptime, or NULL.
 * @return 0, -ENODEV if the sensor is not ready, -ENOTSUP if it does not measure @p spec,
 *         -EINVAL for an invalid @p scale, -ERANGE if a value saturated, -ENODATA if it has no
 *         values yet, or a negative errno.
 */
int pbl_sensor_read(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                    uint32_t scale, int32_t *val, uint64_t *timestamp_us);

/**
 * @brief Read the latest raw values of a channel.
 *
 * The same as pbl_sensor_read(), but with the values the hardware produced, as
 * pbl_sensor_decode_raw() gives them, for checks against limits set in the counts of the part.
 *
 * @param sensor Sensor.
 * @param spec Channel.
 * @param[out] val Raw values, pbl_sensor_num_values() of them, axes in the sensor frame.
 * @param[out] timestamp_us Time of the values in microseconds of uptime, or NULL.
 * @return 0, -ENODEV if the sensor is not ready, -ENOTSUP if it does not measure @p spec,
 *         -ENODATA if it has no values yet, or a negative errno.
 */
int pbl_sensor_read_raw(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        int32_t *val, uint64_t *timestamp_us);

/**
 * @brief Set an attribute.
 *
 * @param sensor Sensor.
 * @param spec Channel the attribute applies to.
 * @param attr Attribute.
 * @param[in,out] val Requested value, updated to the value applied.
 * @return 0, -ENODEV if the sensor is not ready, -ENOTSUP if the attribute is not supported for
 *         @p spec, -EACCES for a read-only attribute, or a negative errno.
 */
int pbl_sensor_attr_set(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val);

/**
 * @brief Get an attribute.
 *
 * @param sensor Sensor.
 * @param spec Channel the attribute applies to.
 * @param attr Attribute.
 * @param[out] val Value.
 * @return 0, -ENODEV if the sensor is not ready, -ENOTSUP if the attribute is not supported for
 *         @p spec, or a negative errno.
 */
int pbl_sensor_attr_get(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val);

/**
 * @brief Get the values an attribute takes.
 *
 * @param sensor Sensor.
 * @param spec Channel the attribute applies to.
 * @param attr Attribute.
 * @param[out] avail Values, valid for as long as the sensor.
 * @return 0, -ENODEV if the sensor is not ready, -ENOTSUP if the driver does not tell them for
 *         @p attr and @p spec, or a negative errno.
 */
int pbl_sensor_attr_get_avail(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                              enum pbl_sensor_attr attr, struct pbl_sensor_attr_avail *avail);

/**
 * @brief Set the listener of batches and events.
 *
 * A sensor has one listener: remove it before setting another. A call the work queue is in the
 * middle of still completes after the listener is removed.
 *
 * @param sensor Sensor.
 * @param listener Listener, or NULL to remove it.
 * @return 0, or -EBUSY if the sensor has another listener.
 */
int pbl_sensor_set_listener(const struct pbl_sensor *sensor,
                            const struct pbl_sensor_listener *listener);

/**
 * @brief Report the frames the sensor has queued, without waiting for the report latency.
 *
 * The listener gets them like any batch, after this call.
 *
 * @param sensor Sensor.
 * @return 0, also when nothing was queued, -ENODEV if the sensor is not ready, -ENOTSUP if the
 *         driver queues no frames, or a negative errno.
 */
int pbl_sensor_flush(const struct pbl_sensor *sensor);

/**
 * @brief Enable or disable the detection of an event.
 *
 * @param sensor Sensor.
 * @param type Event type.
 * @param on True to enable, false to disable.
 * @return 0, -ENODEV if the sensor is not ready, -ENOTSUP if it does not detect @p type, or a
 *         negative errno.
 */
int pbl_sensor_set_event(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type, bool on);

/**
 * @brief Set an event attribute.
 *
 * @param sensor Sensor.
 * @param type Event type.
 * @param attr Attribute.
 * @param[in,out] val Value to set, then the value applied.
 * @return 0, -ENODEV if the sensor is not ready, -ENOTSUP if it does not detect @p type or does
 *         not support @p attr for it, or a negative errno.
 */
int pbl_sensor_event_attr_set(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val);

/**
 * @brief Get an event attribute.
 *
 * @param sensor Sensor.
 * @param type Event type.
 * @param attr Attribute.
 * @param[out] val Value.
 * @return 0, -ENODEV if the sensor is not ready, -ENOTSUP if it does not detect @p type or does
 *         not support @p attr for it, or a negative errno.
 */
int pbl_sensor_event_attr_get(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val);

/**
 * @brief Check whether the detection of an event is enabled.
 *
 * @param sensor Sensor.
 * @param type Event type.
 * @return True if enabled.
 */
bool pbl_sensor_get_event(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type);

/**
 * @brief Decode a channel from frames of a batch, in SI units and the device frame.
 *
 * The same as pbl_sensor_decode_raw(), then pbl_sensor_convert() and pbl_sensor_mount_apply().
 *
 * @param sensor Sensor that reported the batch.
 * @param batch Batch.
 * @param spec Channel.
 * @param scale Multiplier of the SI unit, a power of ten up to 10^9.
 * @param first Index of the first frame.
 * @param count Number of frames.
 * @param[out] out Values, pbl_sensor_num_values() per frame, axes in the device frame.
 * @return Number of values per frame, -ENOENT if the batch does not have the channel, -EINVAL
 *         for an invalid @p scale or frames the batch does not have, or -ERANGE if a value
 *         saturated: @p out is filled all the same.
 */
int pbl_sensor_decode(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch,
                      struct pbl_sensor_chan_spec spec, uint32_t scale, uint16_t first,
                      uint16_t count, int32_t *out);

/**
 * @brief Decode the raw values of a channel from frames of a batch, in the sensor frame.
 *
 * Raw values are those the hardware produced, sign-extended, before any scaling, offset or mount
 * matrix: vectors come in the sensor's own X, Y, Z order. Keep the batch, or a copy of it, to
 * convert them later with pbl_sensor_convert(): its channel descriptors say how.
 *
 * @param batch Batch.
 * @param spec Channel.
 * @param first Index of the first frame.
 * @param count Number of frames.
 * @param[out] out Raw values, pbl_sensor_num_values() per frame.
 * @return Number of values per frame, -ENOENT if the batch does not have the channel, or -EINVAL
 *         for frames the batch does not have.
 */
int pbl_sensor_decode_raw(const struct pbl_sensor_batch *batch, struct pbl_sensor_chan_spec spec,
                          uint16_t first, uint16_t count, int32_t *out);

/**
 * @brief Convert raw values from pbl_sensor_decode_raw() to SI units, in the sensor frame.
 *
 * Applies the scale and bias of each channel. Converting a value derived from raw values, such as
 * an average, gives the same as averaging converted values; a value whose channel has a bias, as
 * a difference of raw values, does not.
 *
 * @param batch Batch the values were decoded from, or a copy of it.
 * @param spec Channel, as given to pbl_sensor_decode_raw().
 * @param scale Multiplier of the SI unit, a power of ten up to 10^9.
 * @param count Number of frames.
 * @param raw Raw values, pbl_sensor_num_values() per frame.
 * @param[out] out Values, pbl_sensor_num_values() per frame; may be @p raw.
 * @return Number of values per frame, -ENOENT if the batch does not have the channel, -EINVAL
 *         for an invalid @p scale, or -ERANGE if a value saturated: @p out is filled all the
 *         same.
 */
int pbl_sensor_convert(const struct pbl_sensor_batch *batch, struct pbl_sensor_chan_spec spec,
                       uint32_t scale, uint16_t count, const int32_t *raw, int32_t *out);

/**
 * @brief Get the mount matrix of a sensor.
 *
 * Device axis @c i is the sum over @c j of <tt>matrix[i][j]</tt> times sensor axis @c j.
 *
 * @param sensor Sensor.
 * @param[out] matrix Matrix, rows by device axis.
 */
void pbl_sensor_get_mount_matrix(const struct pbl_sensor *sensor, int8_t matrix[3][3]);

/**
 * @brief Move vectors from the sensor frame to the device frame, with the mount matrix.
 *
 * @param sensor Sensor.
 * @param count Number of vectors.
 * @param[in,out] xyz Vectors, 3 values each.
 */
void pbl_sensor_mount_apply(const struct pbl_sensor *sensor, uint16_t count, int32_t *xyz);

/**
 * @brief Keep the buffer of a batch past the listener call.
 *
 * Called by the listener. Copy the batch itself, and give the buffer back with
 * pbl_sensor_release() once done with it. The driver reports nothing while it has no free buffer,
 * and loses what its hardware cannot queue meanwhile.
 *
 * @param sensor Sensor.
 * @param batch Batch.
 */
void pbl_sensor_hold(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch);

/**
 * @brief Give back the buffer of a batch kept with pbl_sensor_hold().
 *
 * Callable from any context.
 *
 * @param sensor Sensor.
 * @param batch Batch.
 */
void pbl_sensor_release(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch);

/**
 * @brief Convert a sampling frequency to the longest interval sampling at least that fast.
 *
 * 0 stays 0.
 *
 * @param mhz Frequency in millihertz.
 * @return Interval in microseconds.
 */
static inline uint32_t pbl_sensor_mhz_to_us(int32_t mhz) {
  return (mhz <= 0) ? 0U : (uint32_t)(1000000000ULL / (uint32_t)mhz);
}

/**
 * @brief Convert a sampling interval to a frequency, rounded to the nearest.
 *
 * 0 stays 0.
 *
 * @param us Interval in microseconds.
 * @return Frequency in millihertz.
 */
static inline int32_t pbl_sensor_us_to_mhz(uint32_t us) {
  return (us == 0U) ? 0 : (int32_t)((1000000000ULL + us / 2U) / us);
}

/** @} */
