/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/gpio/pac55xx.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/pac55xx_gpio.h>
#include <hardware/pac55xx_scc.h>

static const struct pbl_gpio_pac55xx *prv_port(const struct pbl_gpio_port *port) {
  return PBL_CONTAINER_OF(port, const struct pbl_gpio_pac55xx, port);
}

static const struct pbl_gpio_pac55xx *prv_intc_port(const struct pbl_intc *intc) {
  return PBL_CONTAINER_OF(intc, const struct pbl_gpio_pac55xx_intc, intc)->port;
}

static inline uint32_t prv_getreg(const struct pbl_gpio_pac55xx *gpio, uint32_t offset) {
  return pbl_readl(gpio->base + offset);
}

static inline void prv_putreg(const struct pbl_gpio_pac55xx *gpio, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, gpio->base + offset);
}

static inline void prv_putbit(const struct pbl_gpio_pac55xx *gpio, uint32_t offset, uint8_t pin,
                              bool set) {
  pbl_modifyl(PBL_BIT(pin), set ? PBL_BIT(pin) : 0U, gpio->base + offset);
}

static int prv_configure(const struct pbl_gpio_port *port, uint8_t pin, uint32_t flags) {
  const struct pbl_gpio_pac55xx *gpio = prv_port(port);
  uint32_t mode;

  if ((flags & PBL_GPIO_OUTPUT) != 0U) {
    mode = ((flags & PBL_GPIO_OPEN_DRAIN) != 0U) ? GPIO_MODE_OPEN_DRAIN : GPIO_MODE_PUSH_PULL;
  } else if ((flags & PBL_GPIO_INPUT) != 0U) {
    mode = GPIO_MODE_INPUT;
  } else {
    mode = GPIO_MODE_ANALOG;
  }

  // The SCC registers are shared with the other ports and the pin controller
  pbl_irq_lock();
  pbl_modifyl(PBL_BIT(pin), ((flags & PBL_GPIO_PULL_UP) != 0U) ? PBL_BIT(pin) : 0U,
              gpio->scc + PAC55XX_SCC_PXPUEN_OFFSET(gpio->index));
  pbl_modifyl(PBL_BIT(pin), ((flags & PBL_GPIO_PULL_DOWN) != 0U) ? PBL_BIT(pin) : 0U,
              gpio->scc + PAC55XX_SCC_PXPDEN_OFFSET(gpio->index));
  pbl_modifyl(SCC_PXMUXSEL_MASK(pin), 0U, gpio->scc + PAC55XX_SCC_PXMUXSEL_OFFSET(gpio->index));

  if ((flags & PBL_GPIO_OUTPUT_INIT_HIGH) != 0U) {
    prv_putreg(gpio, PAC55XX_GPIO_DOSET_OFFSET, PBL_BIT(pin));
  } else if ((flags & PBL_GPIO_OUTPUT_INIT_LOW) != 0U) {
    prv_putreg(gpio, PAC55XX_GPIO_DOCLEAR_OFFSET, PBL_BIT(pin));
  }

  pbl_modifyl(GPIO_MODE_MASK(pin), mode << (2U * pin), gpio->base + PAC55XX_GPIO_MODE_OFFSET);
  pbl_irq_unlock();

  return 0;
}

static int prv_get(const struct pbl_gpio_port *port, uint8_t pin) {
  return (prv_getreg(prv_port(port), PAC55XX_GPIO_IN_OFFSET) & PBL_BIT(pin)) != 0U;
}

static int prv_set(const struct pbl_gpio_port *port, uint8_t pin, bool level) {
  prv_putreg(prv_port(port), level ? PAC55XX_GPIO_DOSET_OFFSET : PAC55XX_GPIO_DOCLEAR_OFFSET,
             PBL_BIT(pin));

  return 0;
}

static int prv_get_multiple(const struct pbl_gpio_port *port, uint8_t bank, uint32_t mask,
                            uint32_t *bits) {
  *bits = prv_getreg(prv_port(port), PAC55XX_GPIO_IN_OFFSET);

  return 0;
}

static int prv_set_multiple(const struct pbl_gpio_port *port, uint8_t bank, uint32_t mask,
                            uint32_t bits) {
  const struct pbl_gpio_pac55xx *gpio = prv_port(port);

  prv_putreg(gpio, PAC55XX_GPIO_DOSET_OFFSET, bits & mask);
  prv_putreg(gpio, PAC55XX_GPIO_DOCLEAR_OFFSET, ~bits & mask);

  return 0;
}

const struct pbl_gpio_port_ops pbl_gpio_pac55xx_port_ops = {
  .configure = prv_configure,
  .get = prv_get,
  .set = prv_set,
  .get_multiple = prv_get_multiple,
  .set_multiple = prv_set_multiple,
};

// Interrupts work on inputs alone, which the line leaves its pin as
static int prv_intc_configure(const struct pbl_intc *intc, uint32_t hwirq, uint32_t type) {
  const struct pbl_gpio_pac55xx *gpio = prv_intc_port(intc);
  uint8_t pin = (uint8_t)hwirq;
  bool level = (type & (PBL_IRQ_TYPE_LEVEL_HIGH | PBL_IRQ_TYPE_LEVEL_LOW)) != 0U;
  bool both = (type & PBL_IRQ_TYPE_EDGE_BOTH) == PBL_IRQ_TYPE_EDGE_BOTH;
  bool high = (type & (PBL_IRQ_TYPE_EDGE_RISING | PBL_IRQ_TYPE_LEVEL_HIGH)) != 0U;

  if ((type & PBL_IRQ_TYPE_LEVEL_HIGH) != 0U && (type & PBL_IRQ_TYPE_LEVEL_LOW) != 0U) {
    return -ENOTSUP;
  }

  pbl_modifyl(GPIO_MODE_MASK(pin), GPIO_MODE_INPUT << (2U * pin),
              gpio->base + PAC55XX_GPIO_MODE_OFFSET);
  prv_putbit(gpio, PAC55XX_GPIO_INTTYPE_OFFSET, pin, level);
  prv_putbit(gpio, PAC55XX_GPIO_INTCFG_OFFSET, pin, high);
  prv_putbit(gpio, PAC55XX_GPIO_INTEDGEBOTH_OFFSET, pin, !level && both);
  prv_putreg(gpio, PAC55XX_GPIO_INTCLEAR_OFFSET, PBL_BIT(pin));

  return 0;
}

// The flag latches while the line is off: a level line still active sets it again at once
static int prv_intc_enable(const struct pbl_intc *intc, uint32_t hwirq) {
  const struct pbl_gpio_pac55xx *gpio = prv_intc_port(intc);

  if ((prv_getreg(gpio, PAC55XX_GPIO_INTTYPE_OFFSET) & PBL_BIT(hwirq)) != 0U) {
    prv_putreg(gpio, PAC55XX_GPIO_INTCLEAR_OFFSET, PBL_BIT(hwirq));
  }
  prv_putbit(gpio, PAC55XX_GPIO_INTEN_OFFSET, (uint8_t)hwirq, true);

  return 0;
}

static int prv_intc_disable(const struct pbl_intc *intc, uint32_t hwirq) {
  const struct pbl_gpio_pac55xx *gpio = prv_intc_port(intc);

  prv_putbit(gpio, PAC55XX_GPIO_INTEN_OFFSET, (uint8_t)hwirq, false);
  prv_putreg(gpio, PAC55XX_GPIO_INTCLEAR_OFFSET, PBL_BIT(hwirq));

  return 0;
}

const struct pbl_intc_ops pbl_gpio_pac55xx_intc_ops = {
  .configure = prv_intc_configure,
  .enable = prv_intc_enable,
  .disable = prv_intc_disable,
};

void pbl_gpio_pac55xx_irq_handler(const struct pbl_gpio_pac55xx *gpio) {
  uint32_t pending =
      prv_getreg(gpio, PAC55XX_GPIO_INTFLAG_OFFSET) & prv_getreg(gpio, PAC55XX_GPIO_INTEN_OFFSET);

  // A level line flags again for as long as its level holds
  prv_putreg(gpio, PAC55XX_GPIO_INTCLEAR_OFFSET, pending);

  while (pending != 0U) {
    pbl_intc_dispatch(gpio->port.intc, (uint32_t)PBL_CTZ(pending));
    pending &= pending - 1U;
  }
}

int pbl_gpio_pac55xx_init(const struct pbl_device *dev) {
  const struct pbl_gpio_pac55xx *gpio =
      prv_port(PBL_CONTAINER_OF(dev, const struct pbl_gpio_port, dev));

  pbl_irq_enable(gpio->irq);

  return 0;
}

#include PBL_DT_INSTANCES(qorvo_pac55723_pinctrl_gpio)
