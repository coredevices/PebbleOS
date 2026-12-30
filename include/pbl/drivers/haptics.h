/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/util/bits.h>

/**
 * @defgroup drivers_haptics Haptics
 * @ingroup drivers
 * @brief Haptic actuator class.
 *
 * A haptic actuator is a struct pbl_haptics device. It vibrates at an amplitude until turned off,
 * or plays a primitive, a short effect that ends by itself. Every call into the driver runs with
 * the device lock held.
 *
 * @code{.c}
 * uint32_t duration_ms;
 *
 * pbl_haptics_play(HAPTICS, PBL_HAPTICS_PRIMITIVE_CLICK, PBL_HAPTICS_AMPLITUDE_MAX, &duration_ms);
 *
 * pbl_haptics_on(HAPTICS, 50);
 * // ...
 * pbl_haptics_off(HAPTICS);
 * @endcode
 * @{
 */

/** @brief Full amplitude. */
#define PBL_HAPTICS_AMPLITUDE_MAX 100U

/** @brief Largest calibration a driver produces, in bytes. */
#define PBL_HAPTICS_CALIBRATION_SIZE_MAX 8U

/** @brief pbl_haptics_on() takes any amplitude, not just on. */
#define PBL_HAPTICS_CAP_AMPLITUDE PBL_BIT(0)
/** @brief The actuator is braked when turned off and at the end of a primitive. */
#define PBL_HAPTICS_CAP_BRAKE PBL_BIT(1)
/** @brief pbl_haptics_calibrate() and pbl_haptics_set_calibration() are supported. */
#define PBL_HAPTICS_CAP_CALIBRATE PBL_BIT(2)

/** @brief Kind of actuator. */
enum pbl_haptics_actuator {
  /** Eccentric rotating mass. */
  PBL_HAPTICS_ACTUATOR_ERM,
  /** Linear resonant actuator. */
  PBL_HAPTICS_ACTUATOR_LRA,
};

/** @brief Short effects played by the driver, from the lightest to the heaviest. */
enum pbl_haptics_primitive {
  /** Lightest effect the actuator renders. */
  PBL_HAPTICS_PRIMITIVE_TICK,
  /** Sharp tap. */
  PBL_HAPTICS_PRIMITIVE_CLICK,
  /** Heavy tap. */
  PBL_HAPTICS_PRIMITIVE_THUD,
  /** Number of primitives. */
  PBL_HAPTICS_PRIMITIVE_COUNT,
};

/** @brief How a primitive is driven, which depends on the actuator and on what it is mounted in. */
struct pbl_haptics_primitive_cfg {
  /** Time the actuator is driven for, in microseconds, before it is braked. */
  uint32_t duration_us;
  /**
   * Drive as a percentage of the rated drive of the actuator. Above 100 the actuator is
   * overdriven, which gets it moving sooner.
   */
  uint16_t amplitude;
};

/** @brief Properties of a haptic actuator. */
struct pbl_haptics_props {
  /** Kind of actuator. */
  enum pbl_haptics_actuator actuator;
  /** Capabilities, PBL_HAPTICS_CAP_*. */
  uint32_t caps;
  /** Primitives pbl_haptics_play() takes, a bit per enum pbl_haptics_primitive. */
  uint32_t primitives;
  /** Nominal resonant frequency in Hz, 0 if the actuator has none. */
  uint16_t f0_hz;
  /**
   * Largest amplitude of a struct pbl_haptics_primitive_cfg, 100 when the actuator is not to be
   * overdriven.
   */
  uint16_t amplitude_max;
};

struct pbl_haptics;

/** @brief The board's haptic actuator. */
extern const struct pbl_haptics *const HAPTICS;

/**
 * @brief Get the properties of an actuator.
 *
 * @param haptics Haptic actuator.
 * @return Properties.
 */
const struct pbl_haptics_props *pbl_haptics_get_props(const struct pbl_haptics *haptics);

/**
 * @brief Vibrate until pbl_haptics_off(), or change the amplitude while vibrating.
 *
 * Stops a primitive that is playing. Without @ref PBL_HAPTICS_CAP_AMPLITUDE any amplitude other
 * than 0 is full amplitude.
 *
 * @param haptics Haptic actuator.
 * @param amplitude Amplitude up to @ref PBL_HAPTICS_AMPLITUDE_MAX, 0 turns the actuator off.
 * @return 0, -EINVAL if @p amplitude is out of range, -ENODEV if the actuator is not ready, or a
 *         negative errno.
 */
int pbl_haptics_on(const struct pbl_haptics *haptics, uint8_t amplitude);

/**
 * @brief Stop vibrating, and any primitive that is playing.
 *
 * @param haptics Haptic actuator.
 * @return 0, -ENODEV if the actuator is not ready, or a negative errno.
 */
int pbl_haptics_off(const struct pbl_haptics *haptics);

/**
 * @brief Play a primitive.
 *
 * Returns once the primitive starts; it ends by itself after @p duration_ms. Replaces whatever
 * the actuator is doing. Some actuators stay awake after a primitive: pbl_haptics_off() once no
 * other follows lets them all go back to their lowest power state.
 *
 * @param haptics Haptic actuator.
 * @param primitive Primitive.
 * @param scale Amplitude of the primitive, 1 to @ref PBL_HAPTICS_AMPLITUDE_MAX.
 * @param[out] duration_ms Time the primitive takes, including the braking, or NULL.
 * @return 0, -ENOTSUP if the actuator does not have @p primitive, -EINVAL if @p scale is out of
 *         range, -ENODEV if the actuator is not ready, or a negative errno.
 */
int pbl_haptics_play(const struct pbl_haptics *haptics, enum pbl_haptics_primitive primitive,
                     uint8_t scale, uint32_t *duration_ms);

/**
 * @brief Set how a primitive is driven.
 *
 * An actuator starts with the primitives of the build's configuration. A primitive tuned for a
 * device is set once, before it is played.
 *
 * @param haptics Haptic actuator.
 * @param primitive Primitive, one of the properties' primitives.
 * @param cfg How to drive it. The driver rounds the duration to what it can time.
 * @return 0, -ENOTSUP if the actuator does not have @p primitive or its primitives are fixed,
 *         -ERANGE if the amplitude is 0 or above the properties' amplitude_max, or the duration
 *         is more or less than the driver can time, -ENODEV if the actuator is not ready, or a
 *         negative errno.
 */
int pbl_haptics_set_primitive(const struct pbl_haptics *haptics,
                              enum pbl_haptics_primitive primitive,
                              const struct pbl_haptics_primitive_cfg *cfg);

/**
 * @brief Calibrate the driver to its actuator, which vibrates meanwhile.
 *
 * The result is applied, and returned to be persisted and passed to
 * pbl_haptics_set_calibration() on later boots.
 *
 * @param haptics Haptic actuator.
 * @param[out] data Calibration, of at least @ref PBL_HAPTICS_CALIBRATION_SIZE_MAX bytes.
 * @param[out] len Size of the calibration in bytes.
 * @return 0, -ENOTSUP without @ref PBL_HAPTICS_CAP_CALIBRATE, -ENODEV if the actuator is not
 *         ready, or a negative errno.
 */
int pbl_haptics_calibrate(const struct pbl_haptics *haptics, uint8_t *data, size_t *len);

/**
 * @brief Apply a calibration returned by pbl_haptics_calibrate().
 *
 * @param haptics Haptic actuator.
 * @param data Calibration.
 * @param len Size of the calibration in bytes.
 * @return 0, -EINVAL if the driver does not accept the calibration, -ENOTSUP without
 *         @ref PBL_HAPTICS_CAP_CALIBRATE, -ENODEV if the actuator is not ready, or a negative
 *         errno.
 */
int pbl_haptics_set_calibration(const struct pbl_haptics *haptics, const uint8_t *data, size_t len);

/** @} */
