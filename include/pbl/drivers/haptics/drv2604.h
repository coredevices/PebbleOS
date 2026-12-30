/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/haptics/driver.h>
#include <pbl/drivers/i2c.h>

/**
 * @defgroup drivers_haptics_drv2604 DRV2604
 * @ingroup drivers_haptics
 * @brief TI DRV2604 @ref drivers_haptics driver, driving an LRA.
 *
 * Vibrates in real-time playback mode. A primitive is a waveform in the chip's memory, which the
 * chip plays and brakes by itself: a drive for a time, set with pbl_haptics_set_primitive() and
 * rounded to the 5 ms the chip counts in, 5 ms to 1275 ms. The chip stays awake after a primitive
 * until pbl_haptics_off().
 *
 * @code{.c}
 * #include <dt-bindings/input/ti-drv260x.h>
 *
 * PBL_HAPTICS_DRV2604_DEFINE(s_drv2604, &s_i2c, 0x5A, PBL_GPIO(&dt_gpio0, 2, 0), DRV260X_LRA_MODE,
 *                         1384, 3009);
 *
 * const struct pbl_haptics *const HAPTICS = &s_drv2604;
 * @endcode
 * @{
 */

/** @brief DRV2604 driver state, owned by the driver. */
struct pbl_haptics_drv2604_state {
  /** Vibrating. */
  bool on;
  /** A primitive was started, and may have ended. */
  bool primitive;
  /** Drive of each primitive: time in the 5 ms the chip counts in, and percentage. */
  struct {
    uint8_t ticks;
    uint8_t percent;
  } primitives[PBL_HAPTICS_PRIMITIVE_COUNT];
};

/** @brief DRV2604 haptic driver. */
struct pbl_haptics_drv2604 {
  /** Haptic actuator, child of the I2C bus. */
  struct pbl_haptics haptics;
  /** Driver state. */
  struct pbl_haptics_drv2604_state *state;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** Enable line. */
  struct pbl_gpio enable;
  /** Actuator mode, DRV260X_LRA_MODE or DRV260X_LRA_NO_CAL_MODE. */
  uint8_t mode;
  /** Rated voltage register value. */
  uint8_t rated_voltage;
  /** Overdrive clamp register value. */
  uint8_t od_clamp;
};

/** @cond INTERNAL_HIDDEN */
// Rated and overdrive voltage registers from millivolts, as Linux computes them
#define DRV2604_VOLTAGE_REG(_mv) ((uint8_t)((_mv) * 255U / 5600U))
/** @endcond */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_haptics_ops pbl_haptics_drv2604_ops;
/** @endcond */

/**
 * @brief Define a DRV2604.
 *
 * @param sym Symbol of the instance, a struct pbl_haptics; the actuator is @c sym.haptics.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param _enable Enable line (struct pbl_gpio).
 * @param _mode Actuator mode, from dt-bindings/input/ti-drv260x.h.
 * @param _rated_mv Rated voltage of the actuator, in millivolts.
 * @param _overdrive_mv Overdrive voltage of the actuator, in millivolts.
 */
#define PBL_HAPTICS_DRV2604_DEFINE(sym, _bus, _addr, _enable, _mode, _rated_mv, _overdrive_mv)     \
  PBL_HAPTICS_STATE_DEFINE(sym);                                                                   \
  static struct pbl_haptics_drv2604_state sym##_drv2604_state;                                     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_haptics_drv2604, struct pbl_haptics, haptics) = {            \
    .haptics = PBL_HAPTICS_INIT(                                                                   \
        sym, "drv2604", &(_bus)->dev, &pbl_haptics_drv2604_ops,                                    \
        .actuator = PBL_HAPTICS_ACTUATOR_LRA,                                                      \
        .caps = PBL_HAPTICS_CAP_AMPLITUDE | PBL_HAPTICS_CAP_BRAKE |                                \
                ((_mode) == DRV260X_LRA_MODE ? PBL_HAPTICS_CAP_CALIBRATE : 0U),                    \
        .primitives = PBL_BIT(PBL_HAPTICS_PRIMITIVE_TICK) | PBL_BIT(PBL_HAPTICS_PRIMITIVE_CLICK) | \
                      PBL_BIT(PBL_HAPTICS_PRIMITIVE_THUD),                                         \
        .amplitude_max = PBL_HAPTICS_AMPLITUDE_MAX),                                               \
    .state = &sym##_drv2604_state,                                                                 \
    .i2c = PBL_I2C_DEV(_bus, _addr),                                                               \
    .enable = _enable,                                                                             \
    .mode = (_mode),                                                                               \
    .rated_voltage = DRV2604_VOLTAGE_REG(_rated_mv),                                               \
    .od_clamp = DRV2604_VOLTAGE_REG(_overdrive_mv),                                                \
  }

/** @} */
