/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/intc.h>
#include <pbl/input/input.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_input_adbs_a320 ADBS-A320
 * @ingroup drivers
 * @brief Avago ADBS-A320 optical finger navigation sensor.
 *
 * The motion of a finger over the sensor is reported as @ref PBL_INPUT_REL_X and
 * @ref PBL_INPUT_REL_Y steps, in the sensor's counts.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_input_adbs_a320_state {
  struct pbl_delayed_work work;
  const struct pbl_input_adbs_a320 *ofn;
};
/** @endcond */

/** @brief ADBS-A320. */
struct pbl_input_adbs_a320 {
  /** Device, child of the I2C bus. */
  struct pbl_device dev;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** MOTION interrupt. */
  struct pbl_irq_spec irq;
  /** MOTION level. */
  struct pbl_gpio motion;
  /** NRST, @c reset-gpios, if connected. */
  struct pbl_gpio reset;
  /** SHTDWN, @c shutdown-gpios, if connected. */
  struct pbl_gpio shutdown;
  /** X counts the other way round, @c avago,inverted-x. */
  bool inverted_x;
  /** Y counts the other way round, @c avago,inverted-y. */
  bool inverted_y;
  /** Runtime state. */
  struct pbl_input_adbs_a320_state *state;
};

/** @cond INTERNAL_HIDDEN */
int pbl_input_adbs_a320_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define and register an ADBS-A320.
 *
 * @param sym Symbol of the struct pbl_input_adbs_a320.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param _irq MOTION interrupt, a struct pbl_irq_spec.
 * @param _motion MOTION level, a struct pbl_gpio.
 * @param _reset NRST, a struct pbl_gpio, or PBL_GPIO_NONE.
 * @param _shutdown SHTDWN, a struct pbl_gpio, or PBL_GPIO_NONE.
 * @param _inverted_x Whether X counts the other way round.
 * @param _inverted_y Whether Y counts the other way round.
 */
#define PBL_INPUT_ADBS_A320_DEFINE(sym, _bus, _addr, _irq, _motion, _reset, _shutdown,     \
                                   _inverted_x, _inverted_y)                               \
  static struct pbl_input_adbs_a320_state sym##_adbs_a320_state;                           \
  PBL_DEVICE_STATE_DEFINE(sym);                                                            \
  PBL_DEVICE_INSTANCE_DEV(sym, struct pbl_input_adbs_a320) = {                             \
    .dev = PBL_DEVICE_INIT_CLASS(sym, "adbs_a320", pbl_input_adbs_a320_init, &(_bus)->dev, \
                                 &pbl_input_class),                                        \
    .i2c = PBL_I2C_DEV(_bus, _addr),                                                       \
    .irq = _irq,                                                                           \
    .motion = _motion,                                                                     \
    .reset = _reset,                                                                       \
    .shutdown = _shutdown,                                                                 \
    .inverted_x = (_inverted_x),                                                           \
    .inverted_y = (_inverted_y),                                                           \
    .state = &sym##_adbs_a320_state,                                                       \
  }

/** @} */
