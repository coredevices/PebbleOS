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

// The ports follow each other at 1 KiB steps from port A, 2 KiB into an 8 KiB boundary
#define PORT_INDEX(gpio) ((((gpio)->base / GD32_GPIO_PORT_SIZE) + 6U) % 8U)

static const struct pbl_gpio_gd32_afio *prv_port(const struct pbl_gpio_port *port) {
  return PBL_CONTAINER_OF(port, const struct pbl_gpio_gd32_afio, port);
}

static const struct pbl_gpio_gd32_afio *prv_intc_port(const struct pbl_intc *intc) {
  return PBL_CONTAINER_OF(intc, const struct pbl_gpio_gd32_afio_intc, intc)->port;
}

static int prv_clk_on(const struct pbl_clk *clk) {
  // The pin controller may have enabled the clock already, which stays on
  if (pbl_clk_is_enabled(clk)) {
    return 0;
  }

  return pbl_clk_enable(clk);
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

// The state of the lines, shared by the ports: the class takes a line one of them holds as busy
struct pbl_intc_line pbl_gpio_gd32_afio_intc_lines[GD32_GPIO_NUM_PINS];
uint32_t pbl_gpio_gd32_afio_intc_enabled[1];

// The port each line serves, which its interrupt goes to
const struct pbl_intc *pbl_gpio_gd32_afio_intc_owners[GD32_GPIO_NUM_PINS];

static struct pbl_irq_spec prv_line(const struct pbl_gpio_gd32_afio *gpio, uint32_t hwirq,
                                    uint32_t type) {
  return (struct pbl_irq_spec)PBL_IRQ_SPEC(gpio->exti, (uint16_t)hwirq, (uint8_t)type);
}

static void prv_line_isr(void *arg) {
  const struct pbl_intc *const *owner = arg;

  pbl_intc_dispatch(*owner, (uint32_t)(owner - pbl_gpio_gd32_afio_intc_owners));
}

// Line n of the EXTI serves pin n of the port taking it, which the AFIO then routes to it
static int prv_intc_configure(const struct pbl_intc *intc, uint32_t hwirq, uint32_t type) {
  const struct pbl_gpio_gd32_afio *gpio = prv_intc_port(intc);
  struct pbl_irq_spec line = prv_line(gpio, hwirq, type);
  int ret;

  if ((type & (PBL_IRQ_TYPE_LEVEL_HIGH | PBL_IRQ_TYPE_LEVEL_LOW)) != 0U) {
    return -ENOTSUP;
  }

  ret = pbl_intc_request(&line, prv_line_isr, (void *)&pbl_gpio_gd32_afio_intc_owners[hwirq]);
  if (ret != 0) {
    return ret;
  }

  pbl_irq_lock();
  pbl_modifyl(AFIO_EXTISS_MASK(hwirq), PBL_FIELD_PREP(AFIO_EXTISS_MASK(hwirq), PORT_INDEX(gpio)),
              gpio->afio + GD32_AFIO_EXTISS_OFFSET(hwirq));
  pbl_irq_unlock();

  return 0;
}

static int prv_intc_enable(const struct pbl_intc *intc, uint32_t hwirq) {
  struct pbl_irq_spec line = prv_line(prv_intc_port(intc), hwirq, 0U);

  return pbl_intc_enable(&line);
}

static int prv_intc_disable(const struct pbl_intc *intc, uint32_t hwirq) {
  struct pbl_irq_spec line = prv_line(prv_intc_port(intc), hwirq, 0U);

  return pbl_intc_disable(&line);
}

static int prv_intc_clear_pending(const struct pbl_intc *intc, uint32_t hwirq) {
  struct pbl_irq_spec line = prv_line(prv_intc_port(intc), hwirq, 0U);

  return pbl_intc_clear_pending(&line);
}

static void prv_intc_free(const struct pbl_intc *intc, uint32_t hwirq) {
  struct pbl_irq_spec line = prv_line(prv_intc_port(intc), hwirq, 0U);

  (void)pbl_intc_free(&line);
}

const struct pbl_intc_ops pbl_gpio_gd32_afio_intc_ops = {
  .configure = prv_intc_configure,
  .enable = prv_intc_enable,
  .disable = prv_intc_disable,
  .free = prv_intc_free,
  .clear_pending = prv_intc_clear_pending,
};

int pbl_gpio_gd32_afio_init(const struct pbl_device *dev) {
  const struct pbl_gpio_gd32_afio *gpio =
      prv_port(PBL_CONTAINER_OF(dev, const struct pbl_gpio_port, dev));
  int ret;

  ret = prv_clk_on(&gpio->clk);
  if (ret != 0) {
    return ret;
  }

  return prv_clk_on(&gpio->afio_clk);
}

#include PBL_DT_INSTANCES(gd_gd32e507_pinctrl_gpio)
