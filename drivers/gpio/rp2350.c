/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/gpio/rp2350.h>
#include <pbl/drivers/pinctrl/rp2350.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

#include <hardware/rp2350_io_bank0.h>
#include <hardware/rp2350_reg.h>
#include <hardware/rp2350_sio.h>

static const struct pbl_gpio_rp2350 *prv_port(const struct pbl_gpio_port *port) {
  return PBL_CONTAINER_OF(port, const struct pbl_gpio_rp2350, port);
}

static const struct pbl_gpio_rp2350 *prv_intc_port(const struct pbl_intc *intc) {
  return PBL_CONTAINER_OF(intc, const struct pbl_gpio_rp2350_intc, intc)->port;
}

static inline void prv_sio_write(const struct pbl_gpio_rp2350 *gpio, uint32_t lo_off,
                                 uint32_t hi_off, uint8_t pin) {
  if (pin < 32U) {
    pbl_writel(PBL_BIT(pin), gpio->sio + lo_off);
  } else {
    pbl_writel(PBL_BIT(pin - 32U), gpio->sio + hi_off);
  }
}

static int prv_configure(const struct pbl_gpio_port *port, uint8_t pin, uint32_t flags) {
  const struct pbl_gpio_rp2350 *gpio = prv_port(port);
  uint32_t bank = pin / 32U;
  uint32_t bit = PBL_BIT(pin % 32U);
  uint32_t pin_cfg = PBL_FIELD_PREP(PBL_PINCTRL_RP2350_PIN_MSK, pin) |
                     PBL_FIELD_PREP(PBL_PINCTRL_RP2350_FUNC_MSK, IO_BANK0_GPIO_CTRL_FUNCSEL_SIO);
  int ret;

  if ((flags & (PBL_GPIO_INPUT | PBL_GPIO_OUTPUT)) != 0U) {
    pin_cfg |= PBL_PINCTRL_RP2350_INPUT_ENABLE;
  }

  if ((flags & PBL_GPIO_PULL_UP) != 0U) {
    pin_cfg |= PBL_PINCTRL_RP2350_PULL_UP;
  } else if ((flags & PBL_GPIO_PULL_DOWN) != 0U) {
    pin_cfg |= PBL_PINCTRL_RP2350_PULL_DOWN;
  }

  pbl_irq_lock();

  if ((flags & PBL_GPIO_OUTPUT) != 0U && (flags & PBL_GPIO_OPEN_DRAIN) != 0U) {
    gpio->state->open_drain[bank] |= bit;
    prv_sio_write(gpio, RP2350_SIO_GPIO_OUT_CLR_OFFSET, RP2350_SIO_GPIO_HI_OUT_CLR_OFFSET, pin);
    if ((flags & PBL_GPIO_OUTPUT_INIT_HIGH) != 0U) {
      prv_sio_write(gpio, RP2350_SIO_GPIO_OE_CLR_OFFSET, RP2350_SIO_GPIO_HI_OE_CLR_OFFSET, pin);
    } else if ((flags & PBL_GPIO_OUTPUT_INIT_LOW) != 0U) {
      prv_sio_write(gpio, RP2350_SIO_GPIO_OE_SET_OFFSET, RP2350_SIO_GPIO_HI_OE_SET_OFFSET, pin);
    }
  } else if ((flags & PBL_GPIO_OUTPUT) != 0U) {
    gpio->state->open_drain[bank] &= ~bit;
    if ((flags & PBL_GPIO_OUTPUT_INIT_HIGH) != 0U) {
      prv_sio_write(gpio, RP2350_SIO_GPIO_OUT_SET_OFFSET, RP2350_SIO_GPIO_HI_OUT_SET_OFFSET, pin);
    } else if ((flags & PBL_GPIO_OUTPUT_INIT_LOW) != 0U) {
      prv_sio_write(gpio, RP2350_SIO_GPIO_OUT_CLR_OFFSET, RP2350_SIO_GPIO_HI_OUT_CLR_OFFSET, pin);
    }
    prv_sio_write(gpio, RP2350_SIO_GPIO_OE_SET_OFFSET, RP2350_SIO_GPIO_HI_OE_SET_OFFSET, pin);
  } else {
    gpio->state->open_drain[bank] &= ~bit;
    prv_sio_write(gpio, RP2350_SIO_GPIO_OE_CLR_OFFSET, RP2350_SIO_GPIO_HI_OE_CLR_OFFSET, pin);
    pin_cfg |= PBL_PINCTRL_RP2350_OUTPUT_DISABLE;
  }

  ret = pbl_pinctrl_rp2350_configure_pin(pin_cfg);

  pbl_irq_unlock();

  return ret;
}

static int prv_get(const struct pbl_gpio_port *port, uint8_t pin) {
  const struct pbl_gpio_rp2350 *gpio = prv_port(port);

  if (pin < 32U) {
    return (pbl_readl(gpio->sio + RP2350_SIO_GPIO_IN_OFFSET) & PBL_BIT(pin)) != 0U;
  }

  return (pbl_readl(gpio->sio + RP2350_SIO_GPIO_HI_IN_OFFSET) & PBL_BIT(pin - 32U)) != 0U;
}

static int prv_set(const struct pbl_gpio_port *port, uint8_t pin, bool level) {
  const struct pbl_gpio_rp2350 *gpio = prv_port(port);

  if ((gpio->state->open_drain[pin / 32U] & PBL_BIT(pin % 32U)) != 0U) {
    if (level) {
      prv_sio_write(gpio, RP2350_SIO_GPIO_OE_CLR_OFFSET, RP2350_SIO_GPIO_HI_OE_CLR_OFFSET, pin);
    } else {
      prv_sio_write(gpio, RP2350_SIO_GPIO_OE_SET_OFFSET, RP2350_SIO_GPIO_HI_OE_SET_OFFSET, pin);
    }
  } else if (level) {
    prv_sio_write(gpio, RP2350_SIO_GPIO_OUT_SET_OFFSET, RP2350_SIO_GPIO_HI_OUT_SET_OFFSET, pin);
  } else {
    prv_sio_write(gpio, RP2350_SIO_GPIO_OUT_CLR_OFFSET, RP2350_SIO_GPIO_HI_OUT_CLR_OFFSET, pin);
  }

  return 0;
}

const struct pbl_gpio_port_ops pbl_gpio_rp2350_port_ops = {
  .configure = prv_configure,
  .get = prv_get,
  .set = prv_set,
};

static int prv_intc_configure(const struct pbl_intc *intc, uint32_t hwirq, uint32_t type) {
  const struct pbl_gpio_rp2350 *gpio = prv_intc_port(intc);
  uint8_t events = 0U;

  switch (type) {
    case PBL_IRQ_TYPE_EDGE_RISING:
      events = IO_BANK0_INT_EDGE_HIGH;
      break;
    case PBL_IRQ_TYPE_EDGE_FALLING:
      events = IO_BANK0_INT_EDGE_LOW;
      break;
    case PBL_IRQ_TYPE_EDGE_BOTH:
      events = IO_BANK0_INT_EDGES;
      break;
    case PBL_IRQ_TYPE_LEVEL_HIGH:
      events = IO_BANK0_INT_LEVEL_HIGH;
      break;
    case PBL_IRQ_TYPE_LEVEL_LOW:
      events = IO_BANK0_INT_LEVEL_LOW;
      break;
    default:
      return -ENOTSUP;
  }

  gpio->state->irq_events[hwirq] = events;

  return 0;
}

static int prv_intc_enable(const struct pbl_intc *intc, uint32_t hwirq) {
  const struct pbl_gpio_rp2350 *gpio = prv_intc_port(intc);
  uint32_t reg = hwirq / 8U;
  uint32_t shift = IO_BANK0_INT_SHIFT(hwirq);
  uint32_t events = gpio->state->irq_events[hwirq];

  if (events == 0U) {
    return -EINVAL;
  }

  pbl_writel(IO_BANK0_INT_EDGES << shift, gpio->io + RP2350_IO_BANK0_INTR_OFFSET(reg));
  pbl_writel(events << shift,
             gpio->io + RP2350_REG_ALIAS_SET + RP2350_IO_BANK0_PROC0_INTE_OFFSET(reg));

  return 0;
}

static int prv_intc_disable(const struct pbl_intc *intc, uint32_t hwirq) {
  const struct pbl_gpio_rp2350 *gpio = prv_intc_port(intc);
  uint32_t reg = hwirq / 8U;
  uint32_t shift = IO_BANK0_INT_SHIFT(hwirq);

  pbl_writel(IO_BANK0_INT_ALL << shift,
             gpio->io + RP2350_REG_ALIAS_CLR + RP2350_IO_BANK0_PROC0_INTE_OFFSET(reg));
  pbl_writel(IO_BANK0_INT_EDGES << shift, gpio->io + RP2350_IO_BANK0_INTR_OFFSET(reg));

  return 0;
}

const struct pbl_intc_ops pbl_gpio_rp2350_intc_ops = {
  .configure = prv_intc_configure,
  .enable = prv_intc_enable,
  .disable = prv_intc_disable,
};

void pbl_gpio_rp2350_irq_handler(const struct pbl_gpio_rp2350 *gpio) {
  uint32_t num_regs = PBL_DIV_ROUND_UP(gpio->port.num_pins, 8U);

  for (uint32_t reg = 0U; reg < num_regs; reg++) {
    uint32_t status = pbl_readl(gpio->io + RP2350_IO_BANK0_PROC0_INTS_OFFSET(reg));

    while (status != 0U) {
      uint32_t pin_in_reg = (uint32_t)PBL_CTZ(status) / 4U;
      uint32_t shift = pin_in_reg * 4U;
      uint32_t events = (status >> shift) & IO_BANK0_INT_ALL;

      if ((events & IO_BANK0_INT_EDGES) != 0U) {
        pbl_writel((events & IO_BANK0_INT_EDGES) << shift,
                   gpio->io + RP2350_IO_BANK0_INTR_OFFSET(reg));
      }
      status &= ~(IO_BANK0_INT_ALL << shift);

      pbl_intc_dispatch(gpio->port.intc, (reg * 8U) + pin_in_reg);
    }
  }
}

int pbl_gpio_rp2350_init(const struct pbl_device *dev) {
  const struct pbl_gpio_rp2350 *gpio =
      prv_port(PBL_CONTAINER_OF(dev, const struct pbl_gpio_port, dev));

  if (gpio->port.num_pins > PBL_GPIO_RP2350_MAX_PINS) {
    return -EINVAL;
  }

  for (uint32_t reg = 0U; reg < PBL_DIV_ROUND_UP(gpio->port.num_pins, 8U); reg++) {
    pbl_writel(0U, gpio->io + RP2350_IO_BANK0_PROC0_INTE_OFFSET(reg));
  }

  pbl_irq_enable(gpio->irq);

  return 0;
}

#include PBL_DT_INSTANCES(raspberrypi_rp2350a_pinctrl_gpio)
