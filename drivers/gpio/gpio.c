/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/gpio/driver.h>
#include <pbl/kernel/assert.h>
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

int pbl_gpio_to_irq(const struct pbl_gpio *gpio, uint32_t type, struct pbl_irq_spec *spec) {
  if (!pbl_gpio_is_connected(gpio) || gpio->port->intc == nullptr) {
    return -ENOTSUP;
  }

  *spec = (struct pbl_irq_spec)PBL_IRQ_SPEC(gpio->port->intc, gpio->pin, type);

  return 0;
}
