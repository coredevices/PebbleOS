/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/gpio/driver.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/intc/driver.h>
#include <pbl/input/input.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/work.h>
#include <pbl/util/size.h>

/**
 * @defgroup drivers_input_tca8418 TCA8418
 * @ingroup drivers
 * @brief TI TCA8418 key matrix scanner.
 *
 * Every key event is reported as a @ref PBL_INPUT_MSC_SCAN of @c (row << 8) | column, then as a
 * @ref PBL_INPUT_EV_KEY with its code in the keymap, or @ref PBL_INPUT_KEY_UNKNOWN.
 *
 * The pins outside the matrix are GPIOs, ROW0-7 as 0-7 and COL0-9 as 8-17, whose inputs
 * interrupt on both edges, e.g. for keys wired to ground with gpio-keys. Their calls may block.
 * @{
 */

/** @brief Pins, ROW0-7 then COL0-9. */
#define PBL_INPUT_TCA8418_NUM_PINS 18U

/** @cond INTERNAL_HIDDEN */
struct pbl_input_tca8418_state {
  struct pbl_work work;
  // Serializes the register updates of the GPIO calls and of the work
  struct pbl_mutex lock;
  const struct pbl_input_tca8418 *tca;
  // Pins whose events reach their interrupt handler, and those so in GPI_EM
  uint32_t gpi_enabled;
  uint32_t gpi_written;
};
/** @endcond */

/** @brief TCA8418. */
struct pbl_input_tca8418 {
  /** Device, child of the I2C bus. */
  struct pbl_device dev;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** Interrupt. */
  struct pbl_irq_spec irq;
  /** Rows, @c keypad,num-rows. */
  uint8_t num_rows;
  /** Columns, @c keypad,num-columns. */
  uint8_t num_cols;
  /** Keymap, @c linux,keymap entries from MATRIX_KEY(). */
  const uint32_t *keymap;
  /** Keymap entries. */
  uint8_t keymap_len;
  /** Interrupt controller of the GPIOs. */
  const struct pbl_intc *intc;
  /** Runtime state. */
  struct pbl_input_tca8418_state *state;
};

/** @cond INTERNAL_HIDDEN */
struct pbl_input_tca8418_gpio {
  struct pbl_gpio_port port;
  const struct pbl_input_tca8418 *tca;
};

struct pbl_input_tca8418_intc {
  struct pbl_intc intc;
  const struct pbl_input_tca8418 *tca;
};

extern const struct pbl_gpio_port_ops pbl_input_tca8418_gpio_ops;
extern const struct pbl_intc_ops pbl_input_tca8418_intc_ops;
int pbl_input_tca8418_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define and register a TCA8418, the GPIO port @p sym _gpio of its other pins and their
 * interrupt controller @p sym _intc.
 *
 * @param sym Symbol of the struct pbl_input_tca8418.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param _irq Interrupt, a struct pbl_irq_spec.
 * @param _num_rows Rows.
 * @param _num_cols Columns.
 * @param ... Keymap entries, from MATRIX_KEY(), if any.
 */
#define PBL_INPUT_TCA8418_DEFINE(sym, _bus, _addr, _irq, _num_rows, _num_cols, ...)               \
  extern const struct pbl_intc sym##_intc;                                                        \
  static const uint32_t sym##_keymap[] = {__VA_ARGS__ __VA_OPT__(, ) 0U};                         \
  static struct pbl_input_tca8418_state sym##_tca8418_state = {.lock = PBL_MUTEX_INITIALIZER};    \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                   \
  PBL_DEVICE_STATE_DEFINE(sym##_gpio);                                                            \
  PBL_INTC_STATE_DEFINE(sym##_intc, PBL_INPUT_TCA8418_NUM_PINS);                                  \
  PBL_DEVICE_INSTANCE_DEV(sym, struct pbl_input_tca8418){                                         \
    .dev = PBL_DEVICE_INIT_CLASS(sym, "tca8418", pbl_input_tca8418_init, &(_bus)->dev,            \
                                 &pbl_input_class),                                               \
    .i2c = PBL_I2C_DEV(_bus, _addr),                                                              \
    .irq = _irq,                                                                                  \
    .num_rows = (_num_rows),                                                                      \
    .num_cols = (_num_cols),                                                                      \
    .keymap = sym##_keymap,                                                                       \
    .keymap_len = PBL_ARRAY_SIZE(sym##_keymap) - 1U,                                              \
    .intc = &sym##_intc,                                                                          \
    .state = &sym##_tca8418_state,                                                                \
  };                                                                                              \
  PBL_DEVICE_INSTANCE(sym##_gpio, struct pbl_input_tca8418_gpio, struct pbl_gpio_port, port){     \
    .port =                                                                                       \
        PBL_GPIO_PORT_INIT(sym##_gpio, "tca8418_gpio", nullptr, &sym##_inst.dev,                  \
                           &pbl_input_tca8418_gpio_ops, PBL_INPUT_TCA8418_NUM_PINS, &sym##_intc), \
    .tca = &sym##_inst,                                                                           \
  };                                                                                              \
  PBL_DEVICE_INSTANCE(sym##_intc, struct pbl_input_tca8418_intc, struct pbl_intc, intc) {         \
    .intc = PBL_INTC_INIT(sym##_intc, "tca8418_intc", nullptr, &sym##_inst.dev,                   \
                          &pbl_input_tca8418_intc_ops),                                           \
    .tca = &sym##_inst,                                                                           \
  }

/** @} */
