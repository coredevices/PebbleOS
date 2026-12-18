/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/gpio/gd32_afio.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/gd32_gpio.h>

static const struct pbl_gpio_gd32_afio *prv_port(const struct pbl_gpio_port *port) {
  return PBL_CONTAINER_OF(port, const struct pbl_gpio_gd32_afio, port);
}

static int prv_configure(const struct pbl_gpio_port *port, uint8_t pin, uint32_t flags) {
  const struct pbl_gpio_gd32_afio *gpio = prv_port(port);
  uint32_t ctl;

  if ((flags & PBL_GPIO_OUTPUT) != 0U) {
    ctl = GPIO_CTL_MD_OUT_50MHZ | ((flags & PBL_GPIO_OPEN_DRAIN) != 0U ? GPIO_CTL_OUT_OD : 0U);
  } else if ((flags & PBL_GPIO_INPUT) == 0U) {
    ctl = GPIO_CTL_MD_INPUT | GPIO_CTL_IN_ANALOG;
  } else if ((flags & (PBL_GPIO_PULL_UP | PBL_GPIO_PULL_DOWN)) != 0U) {
    ctl = GPIO_CTL_MD_INPUT | GPIO_CTL_IN_PULL;
  } else {
    ctl = GPIO_CTL_MD_INPUT | GPIO_CTL_IN_FLOATING;
  }

  pbl_irq_lock();
  // The output register holds the pull of an input, the level of an output
  if ((flags & PBL_GPIO_OUTPUT) != 0U) {
    if ((flags & PBL_GPIO_OUTPUT_INIT_HIGH) != 0U) {
      pbl_writel(PBL_BIT(pin), gpio->base + GD32_GPIO_BOP_OFFSET);
    } else if ((flags & PBL_GPIO_OUTPUT_INIT_LOW) != 0U) {
      pbl_writel(PBL_BIT(pin), gpio->base + GD32_GPIO_BC_OFFSET);
    }
  } else if ((flags & PBL_GPIO_PULL_UP) != 0U) {
    pbl_writel(PBL_BIT(pin), gpio->base + GD32_GPIO_BOP_OFFSET);
  } else if ((flags & PBL_GPIO_PULL_DOWN) != 0U) {
    pbl_writel(PBL_BIT(pin), gpio->base + GD32_GPIO_BC_OFFSET);
  }
  pbl_modifyl(GPIO_CTL_MASK(pin), ctl << GPIO_CTL_SHIFT(pin),
              gpio->base + GD32_GPIO_CTL_OFFSET(pin));
  pbl_irq_unlock();

  return 0;
}

static int prv_get(const struct pbl_gpio_port *port, uint8_t pin) {
  return (pbl_readl(prv_port(port)->base + GD32_GPIO_ISTAT_OFFSET) & PBL_BIT(pin)) != 0U;
}

static int prv_set(const struct pbl_gpio_port *port, uint8_t pin, bool level) {
  pbl_writel(PBL_BIT(pin),
             prv_port(port)->base + (level ? GD32_GPIO_BOP_OFFSET : GD32_GPIO_BC_OFFSET));

  return 0;
}

static int prv_get_multiple(const struct pbl_gpio_port *port, uint8_t bank, uint32_t mask,
                            uint32_t *bits) {
  *bits = pbl_readl(prv_port(port)->base + GD32_GPIO_ISTAT_OFFSET);

  return 0;
}

// The upper half of the register clears the pins
static int prv_set_multiple(const struct pbl_gpio_port *port, uint8_t bank, uint32_t mask,
                            uint32_t bits) {
  pbl_writel((bits & mask) | ((~bits & mask) << GD32_GPIO_NUM_PINS),
             prv_port(port)->base + GD32_GPIO_BOP_OFFSET);

  return 0;
}

const struct pbl_gpio_port_ops pbl_gpio_gd32_afio_ops = {
  .configure = prv_configure,
  .get = prv_get,
  .set = prv_set,
  .get_multiple = prv_get_multiple,
  .set_multiple = prv_set_multiple,
};

int pbl_gpio_gd32_afio_init(const struct pbl_device *dev) {
  const struct pbl_gpio_gd32_afio *gpio =
      prv_port(PBL_CONTAINER_OF(dev, const struct pbl_gpio_port, dev));

  // The pin controller may have enabled the clock already, which stays on
  if (pbl_clk_is_enabled(&gpio->clk)) {
    return 0;
  }

  return pbl_clk_enable(&gpio->clk);
}

#include PBL_DT_INSTANCES(gd_gd32e507_pinctrl_gpio)
