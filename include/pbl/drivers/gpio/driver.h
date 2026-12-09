/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/gpio.h>
#include <pbl/kernel/section.h>

/**
 * @defgroup drivers_gpio_driver GPIO port drivers
 * @ingroup drivers_gpio
 * @brief Interface for GPIO port drivers.
 *
 * A driver embeds a struct pbl_gpio_port in its instance, sets it up with PBL_GPIO_PORT_INIT(),
 * and implements the struct pbl_gpio_port_ops the class calls. Hogs are defined with
 * PBL_GPIO_HOG_DEFINE().
 * @{
 */

/** @brief Class of the GPIO ports. */
extern const struct pbl_device_class pbl_gpio_port_class;

/** @brief Pins of a bank, those get_multiple() and set_multiple() take at once. */
#define PBL_GPIO_BANK_PINS 32U

/** @brief Port driver operations. Levels and flags are physical. */
struct pbl_gpio_port_ops {
  /**
   * Configure a pin. Returns 0 or a negative errno, @c -ENOTSUP for a mode the port lacks,
   * e.g. disconnected.
   */
  int (*configure)(const struct pbl_gpio_port *port, uint8_t pin, uint32_t flags);
  /** Read a pin. Returns 0 or 1, or a negative errno. */
  int (*get)(const struct pbl_gpio_port *port, uint8_t pin);
  /** Drive a pin. Returns 0 or a negative errno. */
  int (*set)(const struct pbl_gpio_port *port, uint8_t pin, bool level);
  /**
   * Optional, with or without set_multiple(). Read the pins of @p mask in bank @p bank at once,
   * bit n of @p bits for pin @ref PBL_GPIO_BANK_PINS * @p bank + n; other bits are ignored.
   * Returns 0 or a negative errno.
   */
  int (*get_multiple)(const struct pbl_gpio_port *port, uint8_t bank, uint32_t mask,
                      uint32_t *bits);
  /**
   * Optional, with or without get_multiple(). Drive the pins of @p mask in bank @p bank at
   * once, pin @ref PBL_GPIO_BANK_PINS * @p bank + n to bit n of @p bits. Returns 0 or a negative
   * errno.
   */
  int (*set_multiple)(const struct pbl_gpio_port *port, uint8_t bank, uint32_t mask, uint32_t bits);
  /** Whether the calls may block, as for a port behind a bus: not from interrupts then. */
  bool can_sleep;
};

/** @brief A GPIO controller. */
struct pbl_gpio_port {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_gpio_port_ops *ops;
  /** Number of pins. */
  uint8_t num_pins;
  /** Interrupt controller of the pins, NULL if the port cannot interrupt. */
  const struct pbl_intc *intc;
  /** Driver init function, or NULL, called before the hogs are configured. */
  int (*init)(const struct pbl_device *dev);
};

/** @cond INTERNAL_HIDDEN */
int pbl_gpio_port_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Initializer for a struct pbl_gpio_port.
 *
 * @param sym Symbol of the port instance, with its state defined by PBL_DEVICE_STATE_DEFINE().
 * @param _name Name.
 * @param _init Driver init function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _num_pins Number of pins.
 * @param _intc Interrupt controller of the pins, or NULL.
 */
#define PBL_GPIO_PORT_INIT(sym, _name, _init, _parent, _ops, _num_pins, _intc)                    \
  {                                                                                               \
    .dev =                                                                                        \
        PBL_DEVICE_INIT_CLASS(sym, _name, pbl_gpio_port_dev_init, _parent, &pbl_gpio_port_class), \
    .ops = (_ops),                                                                                \
    .num_pins = (_num_pins),                                                                      \
    .intc = (_intc),                                                                              \
    .init = (_init),                                                                              \
  }

#ifdef CONFIG_GPIO_HOG
/** @brief A pin a port configures when it is initialized. */
struct pbl_gpio_hog {
  /** Port. */
  const struct pbl_gpio_port *port;
  /** Pin number on the port. */
  uint8_t pin;
  /** Wiring and configuration flags. */
  uint16_t flags;
};

/**
 * @brief Define a hog of a port.
 *
 * @param _port Symbol of the port, a struct pbl_gpio_port.
 * @param _idx Index of the hog among those of the port.
 * @param _pin Pin number on the port.
 * @param _dt_flags Flags of the pin, those of <dt-bindings/gpio/gpio.h>.
 * @param _config One of PBL_GPIO_INPUT, PBL_GPIO_OUTPUT_INACTIVE and PBL_GPIO_OUTPUT_ACTIVE.
 */
#define PBL_GPIO_HOG_DEFINE(_port, _idx, _pin, _dt_flags, _config)          \
  static const struct pbl_gpio_hog _port##_hog_##_idx PBL_ITERABLE_SECTION( \
      const struct pbl_gpio_hog, gpio_hogs, #_port) = {                     \
    .port = &(_port),                                                       \
    .pin = (_pin),                                                          \
    .flags = PBL_GPIO_DT_FLAGS(_dt_flags) | (_config),                      \
  }
#endif

/** @} */
