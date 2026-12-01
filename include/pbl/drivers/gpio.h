/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/intc.h>
#include <pbl/kernel/section.h>

/**
 * @defgroup drivers_gpio GPIO
 * @ingroup drivers
 * @brief GPIO controller class.
 *
 * A GPIO controller, an SoC port or a peripheral with GPIOs on it, is a struct pbl_gpio_port
 * device. A pin is a struct pbl_gpio: port, pin number and wiring flags (polarity, pulls, open
 * drain), so callers deal in logical levels.
 *
 * @code{.c}
 * static const struct pbl_gpio s_reset = PBL_GPIO(&dt_gpio1, 28, PBL_GPIO_ACTIVE_LOW);
 *
 * pbl_gpio_configure(&s_reset, PBL_GPIO_OUTPUT_ACTIVE);
 * pbl_gpio_set(&s_reset, false);
 *
 * pbl_gpio_configure(&dev->int_gpio, PBL_GPIO_INPUT);
 * bool active = pbl_gpio_get(&dev->int_gpio) > 0;
 * @endcode
 *
 * A pin configured with neither @ref PBL_GPIO_INPUT nor @ref PBL_GPIO_OUTPUT, i.e.
 * @ref PBL_GPIO_DISCONNECTED, is released: not driven and its input buffer off, with only the
 * pulls of its wiring flags applied. The board then sets the level of the line, e.g. through
 * @c GPIO_PULL_DOWN or an external pull.
 *
 * A port that can interrupt has a child interrupt controller whose line numbers are the pin
 * numbers. Drivers whose pin is described as a GPIO, such as buttons, get its line with
 * pbl_gpio_to_irq():
 *
 * @code{.c}
 * struct pbl_irq_spec irq;
 *
 * pbl_gpio_to_irq(&dev->gpio, PBL_IRQ_TYPE_EDGE_BOTH, &irq);
 * pbl_intc_request(&irq, prv_handler, dev);
 * @endcode
 *
 * A port may have hogs, as the GPIO hogs of Linux: pins it configures itself when it is
 * initialized, as an input or as an output at a level, for lines no driver takes, e.g. the reset
 * of a part that is not used. They are defined with PBL_GPIO_HOG_DEFINE(), whatever the driver
 * of the port, and need @c CONFIG_GPIO_HOG. A hogged pin is not for consumers.
 * @{
 */

/**
 * @name Wiring flags
 * Describe the pin as routed on the board, stored in struct pbl_gpio.
 * @{
 */
/** The pin is active when low. */
#define PBL_GPIO_ACTIVE_LOW (1U << 0)
/** Enable the pull-up. */
#define PBL_GPIO_PULL_UP (1U << 1)
/** Enable the pull-down. */
#define PBL_GPIO_PULL_DOWN (1U << 2)
/** Drive the output low only. */
#define PBL_GPIO_OPEN_DRAIN (1U << 3)
/** @} */

/**
 * @name Configuration flags
 * Passed to pbl_gpio_configure(), OR'ed with the wiring flags.
 * @{
 */
/** Not driven, input buffer off; only the wiring pulls apply. */
#define PBL_GPIO_DISCONNECTED 0U
/** Input. */
#define PBL_GPIO_INPUT (1U << 4)
/** Output, keeping the current level. */
#define PBL_GPIO_OUTPUT (1U << 5)
/** Physical initial level low. */
#define PBL_GPIO_OUTPUT_INIT_LOW (1U << 6)
/** Physical initial level high. */
#define PBL_GPIO_OUTPUT_INIT_HIGH (1U << 7)
/** The initial level is logical: inverted on an active-low pin. */
#define PBL_GPIO_OUTPUT_INIT_LOGICAL (1U << 8)

/** Output, physically low. */
#define PBL_GPIO_OUTPUT_LOW (PBL_GPIO_OUTPUT | PBL_GPIO_OUTPUT_INIT_LOW)
/** Output, physically high. */
#define PBL_GPIO_OUTPUT_HIGH (PBL_GPIO_OUTPUT | PBL_GPIO_OUTPUT_INIT_HIGH)
/** Output, inactive. */
#define PBL_GPIO_OUTPUT_INACTIVE (PBL_GPIO_OUTPUT_LOW | PBL_GPIO_OUTPUT_INIT_LOGICAL)
/** Output, active. */
#define PBL_GPIO_OUTPUT_ACTIVE (PBL_GPIO_OUTPUT_HIGH | PBL_GPIO_OUTPUT_INIT_LOGICAL)
/** @} */

struct pbl_gpio_port;

/** @brief Class of the GPIO ports. */
extern const struct pbl_device_class pbl_gpio_port_class;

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
#ifdef CONFIG_GPIO_HOG
  /** Driver init function, or NULL, called before the hogs are configured. */
  int (*init)(const struct pbl_device *dev);
#endif
};

/** @cond INTERNAL_HIDDEN */
#ifdef CONFIG_GPIO_HOG
int pbl_gpio_port_dev_init(const struct pbl_device *dev);

#define PBL_GPIO__DEV_INIT(_init)    pbl_gpio_port_dev_init
#define PBL_GPIO__DRIVER_INIT(_init) .init = (_init),
#else
#define PBL_GPIO__DEV_INIT(_init) _init
#define PBL_GPIO__DRIVER_INIT(_init)
#endif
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
#define PBL_GPIO_PORT_INIT(sym, _name, _init, _parent, _ops, _num_pins, _intc)   \
  {                                                                              \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, PBL_GPIO__DEV_INIT(_init), _parent, \
                                 &pbl_gpio_port_class),                          \
    .ops = (_ops),                                                               \
    .num_pins = (_num_pins),                                                     \
    PBL_GPIO__DRIVER_INIT(_init).intc = (_intc),                                 \
  }

/**
 * @brief Pin flags from the flags cell of a devicetree GPIO specifier.
 *
 * @param f Flags, those of <dt-bindings/gpio/gpio.h>.
 */
#define PBL_GPIO_DT_FLAGS(f)                                                                       \
  ((((f) & 0x1U) ? PBL_GPIO_ACTIVE_LOW : 0U) |                                                     \
   ((((f) & 0x6U) == 0x6U) ? PBL_GPIO_OPEN_DRAIN : 0U) | (((f) & 0x10U) ? PBL_GPIO_PULL_UP : 0U) | \
   (((f) & 0x20U) ? PBL_GPIO_PULL_DOWN : 0U))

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

/** @brief A pin as wired on the board. */
struct pbl_gpio {
  /** Port, NULL if not connected. */
  const struct pbl_gpio_port *port;
  /** Pin number on the port. */
  uint8_t pin;
  /** Wiring flags. */
  uint8_t flags;
};

/**
 * @brief Initializer for a struct pbl_gpio.
 *
 * @param _port Port.
 * @param _pin Pin number on the port.
 * @param _flags Wiring flags.
 */
#define PBL_GPIO(_port, _pin, _flags) {.port = (_port), .pin = (_pin), .flags = (_flags)}

/** @brief Initializer for a struct pbl_gpio without a line. */
#define PBL_GPIO_NONE PBL_GPIO(nullptr, 0, 0)

/**
 * @brief Check whether a pin is connected.
 *
 * @param gpio Pin.
 * @return True if the pin has a port.
 */
static inline bool pbl_gpio_is_connected(const struct pbl_gpio *gpio) {
  return gpio->port != nullptr;
}

/**
 * @brief Check whether the calls on a GPIO may block, so must not be made from interrupts.
 *
 * @param gpio GPIO.
 * @return True for a port behind a bus.
 */
static inline bool pbl_gpio_can_sleep(const struct pbl_gpio *gpio) {
  return gpio->port->ops->can_sleep;
}

/**
 * @brief Bring up the port of a pin, for a user that runs before the devices are initialized.
 *
 * @param gpio Pin.
 * @return 0, or @c -ENODEV if the port failed to come up.
 */
int pbl_gpio_init(const struct pbl_gpio *gpio);

/**
 * @brief Configure a pin.
 *
 * @param gpio Pin, on a ready port.
 * @param flags Configuration flags, OR'ed with the pin's wiring flags.
 * @return 0, @c -EINVAL if the pin is not on the port, @c -ENOTSUP if the port does not
 * support the configuration, or another negative errno.
 */
int pbl_gpio_configure(const struct pbl_gpio *gpio, uint32_t flags);

/**
 * @brief Read the logical level of a pin.
 *
 * @param gpio Pin.
 * @return 1 if active, 0 if not, or a negative errno.
 */
int pbl_gpio_get(const struct pbl_gpio *gpio);

/**
 * @brief Drive the logical level of a pin.
 *
 * @param gpio Pin.
 * @param active True to activate.
 * @return 0 or a negative errno.
 */
int pbl_gpio_set(const struct pbl_gpio *gpio, bool active);

/**
 * @brief Read the physical level of a pin.
 *
 * @param gpio Pin.
 * @return 1 if high, 0 if low, or a negative errno.
 */
int pbl_gpio_get_raw(const struct pbl_gpio *gpio);

/**
 * @brief Drive the physical level of a pin.
 *
 * @param gpio Pin.
 * @param level True for high.
 * @return 0 or a negative errno.
 */
int pbl_gpio_set_raw(const struct pbl_gpio *gpio, bool level);

/**
 * @brief Get the interrupt line of a pin.
 *
 * @param gpio Pin.
 * @param type Trigger type, physical.
 * @param[out] spec Line.
 * @return 0, or @c -ENOTSUP if the port cannot interrupt.
 */
int pbl_gpio_to_irq(const struct pbl_gpio *gpio, uint32_t type, struct pbl_irq_spec *spec);

/** @} */
