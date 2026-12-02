/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/gpio/nrf5.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/reboot.h>
#include <pbl/util/misc.h>

#include <hardware/nrf52_gpio.h>

#define MAX_PORTS 2U

static const struct pbl_gpio_nrf5 *s_ports[MAX_PORTS];
// Pins of each port that wake the system from System OFF when high, when low, or both for a change
static uint32_t s_wake_high[MAX_PORTS];
static uint32_t s_wake_low[MAX_PORTS];

static const struct pbl_gpio_nrf5 *prv_port(const struct pbl_gpio_port *port) {
  return PBL_CONTAINER_OF(port, const struct pbl_gpio_nrf5, port);
}

static const struct pbl_gpio_nrf5 *prv_intc_port(const struct pbl_intc *intc) {
  return PBL_CONTAINER_OF(intc, const struct pbl_gpio_nrf5_intc, intc)->port;
}

static inline void prv_putreg(const struct pbl_gpio_nrf5 *gpio, uint32_t offset, uint32_t value) {
  pbl_writel(value, gpio->base + offset);
}

static inline uint32_t prv_getreg(const struct pbl_gpio_nrf5 *gpio, uint32_t offset) {
  return pbl_readl(gpio->base + offset);
}

static int prv_configure(const struct pbl_gpio_port *port, uint8_t pin, uint32_t flags) {
  const struct pbl_gpio_nrf5 *gpio = prv_port(port);
  uint32_t cnf;

  if ((flags & PBL_GPIO_PULL_UP) != 0U) {
    cnf = PBL_FIELD_PREP(GPIO_PIN_CNF_PULL_MASK, GPIO_PIN_CNF_PULL_UP);
  } else if ((flags & PBL_GPIO_PULL_DOWN) != 0U) {
    cnf = PBL_FIELD_PREP(GPIO_PIN_CNF_PULL_MASK, GPIO_PIN_CNF_PULL_DOWN);
  } else {
    cnf = PBL_FIELD_PREP(GPIO_PIN_CNF_PULL_MASK, GPIO_PIN_CNF_PULL_DISABLED);
  }

  if ((flags & PBL_GPIO_OUTPUT) != 0U) {
    if ((flags & PBL_GPIO_OUTPUT_INIT_HIGH) != 0U) {
      prv_putreg(gpio, NRF52_GPIO_OUTSET_OFFSET, PBL_BIT(pin));
    } else if ((flags & PBL_GPIO_OUTPUT_INIT_LOW) != 0U) {
      prv_putreg(gpio, NRF52_GPIO_OUTCLR_OFFSET, PBL_BIT(pin));
    }

    cnf |= GPIO_PIN_CNF_DIR_OUTPUT;
  }

  cnf |= PBL_FIELD_PREP(GPIO_PIN_CNF_DRIVE_MASK, ((flags & PBL_GPIO_OPEN_DRAIN) != 0U)
                                                     ? GPIO_PIN_CNF_DRIVE_S0D1
                                                     : GPIO_PIN_CNF_DRIVE_S0S1);

  if ((flags & PBL_GPIO_INPUT) == 0U) {
    cnf |= GPIO_PIN_CNF_INPUT_DISCONNECT;
  }

  prv_putreg(gpio, NRF52_GPIO_PIN_CNF_OFFSET(pin), cnf);

  return 0;
}

static int prv_get(const struct pbl_gpio_port *port, uint8_t pin) {
  return (prv_getreg(prv_port(port), NRF52_GPIO_IN_OFFSET) & PBL_BIT(pin)) != 0U;
}

static int prv_set(const struct pbl_gpio_port *port, uint8_t pin, bool level) {
  prv_putreg(prv_port(port), level ? NRF52_GPIO_OUTSET_OFFSET : NRF52_GPIO_OUTCLR_OFFSET,
             PBL_BIT(pin));

  return 0;
}

const struct pbl_gpio_port_ops pbl_gpio_nrf5_port_ops = {
  .configure = prv_configure,
  .get = prv_get,
  .set = prv_set,
};

static int prv_intc_configure(const struct pbl_intc *intc, uint32_t hwirq, uint32_t type) {
  const struct pbl_gpio_nrf5 *gpio = prv_intc_port(intc);

  return pbl_gpio_nrf5_gpiote_configure(gpio->gpiote, intc, hwirq, gpio->index * 32U + hwirq, type);
}

static int prv_intc_enable(const struct pbl_intc *intc, uint32_t hwirq) {
  return pbl_gpio_nrf5_gpiote_enable(prv_intc_port(intc)->gpiote, intc, hwirq);
}

static int prv_intc_disable(const struct pbl_intc *intc, uint32_t hwirq) {
  return pbl_gpio_nrf5_gpiote_disable(prv_intc_port(intc)->gpiote, intc, hwirq);
}

static int prv_intc_set_wake(const struct pbl_intc *intc, uint32_t hwirq, uint32_t type) {
  const struct pbl_gpio_nrf5 *gpio = prv_intc_port(intc);

  s_wake_high[gpio->index] &= ~PBL_BIT(hwirq);
  s_wake_low[gpio->index] &= ~PBL_BIT(hwirq);
  if ((type & (PBL_IRQ_TYPE_LEVEL_HIGH | PBL_IRQ_TYPE_EDGE_RISING)) != 0U) {
    s_wake_high[gpio->index] |= PBL_BIT(hwirq);
  }
  if ((type & (PBL_IRQ_TYPE_LEVEL_LOW | PBL_IRQ_TYPE_EDGE_FALLING)) != 0U) {
    s_wake_low[gpio->index] |= PBL_BIT(hwirq);
  }

  return 0;
}

static void prv_intc_free(const struct pbl_intc *intc, uint32_t hwirq) {
  const struct pbl_gpio_nrf5 *gpio = prv_intc_port(intc);

  s_wake_high[gpio->index] &= ~PBL_BIT(hwirq);
  s_wake_low[gpio->index] &= ~PBL_BIT(hwirq);
  pbl_gpio_nrf5_gpiote_free(gpio->gpiote, intc, hwirq);
}

const struct pbl_intc_ops pbl_gpio_nrf5_intc_ops = {
  .configure = prv_intc_configure,
  .enable = prv_intc_enable,
  .disable = prv_intc_disable,
  .set_wake = prv_intc_set_wake,
  .free = prv_intc_free,
};

// Only SENSE wakes from System OFF. A pin waking on a change senses the level opposite to the
// current one.
static void prv_arm_wake(enum pbl_sys_off_mode mode, void *user_data) {
  for (uint32_t index = 0U; index < MAX_PORTS; index++) {
    const struct pbl_gpio_nrf5 *gpio = s_ports[index];
    uint32_t pins = s_wake_high[index] | s_wake_low[index];

    if (gpio == nullptr) {
      continue;
    }

    for (uint32_t pin = 0U; pin < 32U; pin++) {
      bool high;

      if ((pins & PBL_BIT(pin)) == 0U) {
        continue;
      }

      pbl_gpio_nrf5_gpiote_free(gpio->gpiote, gpio->port.intc, pin);

      if ((s_wake_low[index] & PBL_BIT(pin)) == 0U) {
        high = true;
      } else if ((s_wake_high[index] & PBL_BIT(pin)) == 0U) {
        high = false;
      } else {
        high = (prv_getreg(gpio, NRF52_GPIO_IN_OFFSET) & PBL_BIT(pin)) == 0U;
      }

      pbl_modifyl(GPIO_PIN_CNF_SENSE_MASK,
                  PBL_FIELD_PREP(GPIO_PIN_CNF_SENSE_MASK,
                                 high ? GPIO_PIN_CNF_SENSE_HIGH : GPIO_PIN_CNF_SENSE_LOW),
                  gpio->base + NRF52_GPIO_PIN_CNF_OFFSET(pin));
    }
  }
}

// Last, so that power-off handlers that end the system run first
PBL_SYS_OFF_HANDLER_DEFINE(gpio_nrf5_wake, PBL_SYS_OFF_POWER_OFF, PBL_SYS_OFF_PRIO_LOW,
                           prv_arm_wake, nullptr);

int pbl_gpio_nrf5_init(const struct pbl_device *dev) {
  const struct pbl_gpio_nrf5 *gpio =
      prv_port(PBL_CONTAINER_OF(dev, const struct pbl_gpio_port, dev));

  if (gpio->index >= MAX_PORTS) {
    return -EINVAL;
  }

  s_ports[gpio->index] = gpio;

  return 0;
}

#include PBL_DT_INSTANCES(nordic_nrf52832_gpio)
