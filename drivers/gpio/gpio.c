/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/gpio/driver.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/compiler.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

PBL_DEVICE_CLASS_DEFINE(pbl_gpio_port_class, "gpio");

#ifdef CONFIG_GPIO_HOG
PBL_ITERABLE_SECTION_DECLARE(const struct pbl_gpio_hog, gpio_hogs);
#endif

static int prv_configure(const struct pbl_gpio_port *port, uint8_t pin, uint32_t flags) {
  if (pin >= port->num_pins) {
    return -EINVAL;
  }

  if ((flags & PBL_GPIO_OUTPUT_INIT_LOGICAL) && (flags & PBL_GPIO_ACTIVE_LOW) &&
      (flags & (PBL_GPIO_OUTPUT_INIT_LOW | PBL_GPIO_OUTPUT_INIT_HIGH))) {
    flags ^= PBL_GPIO_OUTPUT_INIT_LOW | PBL_GPIO_OUTPUT_INIT_HIGH;
  }
  flags &= ~PBL_GPIO_OUTPUT_INIT_LOGICAL;

  return port->ops->configure(port, pin, flags);
}

int pbl_gpio_port_dev_init(const struct pbl_device *dev) {
  const struct pbl_gpio_port *port = PBL_CONTAINER_OF(dev, const struct pbl_gpio_port, dev);
  int ret;

  if (port->init != nullptr) {
    ret = port->init(dev);
    if (ret != 0) {
      return ret;
    }
  }

#ifdef CONFIG_GPIO_HOG
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_gpio_hog, gpio_hogs, hog) {
    if (hog->port != port) {
      continue;
    }

    ret = prv_configure(port, hog->pin, hog->flags);
    if (ret != 0) {
      return ret;
    }
  }
#endif

  // Its interrupt controller is up with it, for users of pbl_gpio_to_irq()
  return (pbl_device_init_children(dev) == 0) ? 0 : -EIO;
}

int pbl_gpio_init(const struct pbl_gpio *gpio) {
  if (!pbl_gpio_is_connected(gpio)) {
    return 0;
  }

  return pbl_device_init(&gpio->port->dev) == 0 ? 0 : -ENODEV;
}

bool pbl_gpio_can_sleep(const struct pbl_gpio *gpio) {
  return pbl_gpio_is_connected(gpio) && gpio->port->ops->can_sleep;
}

int pbl_gpio_configure(const struct pbl_gpio *gpio, uint32_t flags) {
  if (!pbl_gpio_is_connected(gpio)) {
    return 0;
  }

  PBL_ASSERTN(pbl_device_is_ready(&gpio->port->dev));

  return prv_configure(gpio->port, gpio->pin, flags | gpio->flags);
}

int pbl_gpio_get_raw(const struct pbl_gpio *gpio) {
  if (!pbl_gpio_is_connected(gpio)) {
    return 0;
  }

  return gpio->port->ops->get(gpio->port, gpio->pin);
}

int pbl_gpio_set_raw(const struct pbl_gpio *gpio, bool level) {
  if (!pbl_gpio_is_connected(gpio)) {
    return 0;
  }

  return gpio->port->ops->set(gpio->port, gpio->pin, level);
}

int pbl_gpio_get(const struct pbl_gpio *gpio) {
  int level;

  if (!pbl_gpio_is_connected(gpio)) {
    return 0;
  }

  level = pbl_gpio_get_raw(gpio);
  if (level < 0) {
    return level;
  }

  return (gpio->flags & PBL_GPIO_ACTIVE_LOW) ? !level : level;
}

int pbl_gpio_set(const struct pbl_gpio *gpio, bool active) {
  return pbl_gpio_set_raw(gpio, (gpio->flags & PBL_GPIO_ACTIVE_LOW) ? !active : active);
}

int pbl_gpio_array_init(struct pbl_gpio_array *array, const struct pbl_gpio *gpios, size_t num) {
  const struct pbl_gpio_port *port = nullptr;
  bool one_bank = true;

  if (num > PBL_GPIO_ARRAY_MAX) {
    return -EINVAL;
  }

  *array = (struct pbl_gpio_array){
    .gpios = gpios,
    .num = (uint8_t)num,
    .in_order = true,
  };

  for (size_t n = 0U; n < num; n++) {
    uint8_t bank = gpios[n].pin / PBL_GPIO_BANK_PINS;
    uint8_t bit = gpios[n].pin % PBL_GPIO_BANK_PINS;

    if (!pbl_gpio_is_connected(&gpios[n])) {
      array->in_order = false;
      continue;
    }

    if (port == nullptr) {
      port = gpios[n].port;
      array->bank = bank;
      array->first = bit;
    } else if (gpios[n].port != port || bank != array->bank) {
      one_bank = false;
    }
    if (bit != array->first + n) {
      array->in_order = false;
    }

    array->mask |= PBL_BIT(bit);
    if ((gpios[n].flags & PBL_GPIO_ACTIVE_LOW) != 0U) {
      array->invert |= PBL_BIT(n);
    }
  }

  if (port != nullptr && one_bank) {
    array->port = port;
    array->get_multiple = port->ops->get_multiple != nullptr;
    array->set_multiple = port->ops->set_multiple != nullptr;
  }

  return 0;
}

static int prv_array_get_any(const struct pbl_gpio_array *array, uint32_t *values) {
  uint32_t result = 0U;

  if (array->get_multiple) {
    uint32_t bits;
    int ret = array->port->ops->get_multiple(array->port, array->bank, array->mask, &bits);

    if (ret != 0) {
      return ret;
    }

    for (uint8_t n = 0U; n < array->num; n++) {
      const struct pbl_gpio *gpio = &array->gpios[n];

      if (pbl_gpio_is_connected(gpio) && (bits & PBL_BIT(gpio->pin % PBL_GPIO_BANK_PINS)) != 0U) {
        result |= PBL_BIT(n);
      }
    }
  } else {
    for (uint8_t n = 0U; n < array->num; n++) {
      int level = pbl_gpio_get_raw(&array->gpios[n]);

      if (level < 0) {
        return level;
      }
      if (level != 0) {
        result |= PBL_BIT(n);
      }
    }
  }

  *values = result;

  return 0;
}

// Pins in order on one port, inline in both reads; the others out of line
static PBL_ALWAYS_INLINE int prv_array_get_raw(const struct pbl_gpio_array *array,
                                               uint32_t *values) {
  uint32_t bits;
  int ret;

  if (!array->get_multiple || !array->in_order) {
    return prv_array_get_any(array, values);
  }

  ret = array->port->ops->get_multiple(array->port, array->bank, array->mask, &bits);
  if (ret != 0) {
    return ret;
  }

  *values = (bits & array->mask) >> array->first;

  return 0;
}

int pbl_gpio_array_get_raw(const struct pbl_gpio_array *array, uint32_t *values) {
  return prv_array_get_raw(array, values);
}

int pbl_gpio_array_set_raw(const struct pbl_gpio_array *array, uint32_t values) {
  if (array->set_multiple) {
    uint32_t bits = 0U;

    if (array->in_order) {
      bits = values << array->first;
    } else {
      for (uint8_t n = 0U; n < array->num; n++) {
        const struct pbl_gpio *gpio = &array->gpios[n];

        if (pbl_gpio_is_connected(gpio) && (values & PBL_BIT(n)) != 0U) {
          bits |= PBL_BIT(gpio->pin % PBL_GPIO_BANK_PINS);
        }
      }
    }

    return array->port->ops->set_multiple(array->port, array->bank, array->mask,
                                          bits & array->mask);
  }

  for (uint8_t n = 0U; n < array->num; n++) {
    int ret = pbl_gpio_set_raw(&array->gpios[n], (values & PBL_BIT(n)) != 0U);

    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

int pbl_gpio_array_get(const struct pbl_gpio_array *array, uint32_t *values) {
  int ret = prv_array_get_raw(array, values);

  if (ret != 0) {
    return ret;
  }

  *values ^= array->invert;

  return 0;
}

int pbl_gpio_array_set(const struct pbl_gpio_array *array, uint32_t values) {
  return pbl_gpio_array_set_raw(array, values ^ array->invert);
}

int pbl_gpio_to_irq(const struct pbl_gpio *gpio, uint32_t type, struct pbl_irq_spec *spec) {
  if (!pbl_gpio_is_connected(gpio) || gpio->port->intc == nullptr) {
    return -ENOTSUP;
  }

  *spec = (struct pbl_irq_spec)PBL_IRQ_SPEC(gpio->port->intc, gpio->pin, type);

  return 0;
}
