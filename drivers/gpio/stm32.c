/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/gpio/stm32.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#ifdef CONFIG_SOC_STM32_HAS_WAKEUP_PINS
#include <pbl/soc/st/pwr.h>
#endif

#include <hardware/stm32_gpio.h>

// The ports follow each other at 1 KiB steps from port A
#define PORT_INDEX(base) (((base) / STM32_GPIO_PORT_SIZE) % 16U)

// Other cores share the registers on some SoCs: their hardware spinlock takes them, and locks
// interrupts, which alone protect them otherwise
static int prv_lock(const struct pbl_hwspinlock *lock) {
#ifdef CONFIG_HWSPINLOCK
  return pbl_hwspinlock_lock(lock);
#else
  (void)lock;
  pbl_irq_lock();

  return 0;
#endif
}

static void prv_unlock(const struct pbl_hwspinlock *lock) {
#ifdef CONFIG_HWSPINLOCK
  pbl_hwspinlock_unlock(lock);
#else
  (void)lock;
  pbl_irq_unlock();
#endif
}

static const struct pbl_gpio_stm32 *prv_port(const struct pbl_gpio_port *port) {
  return PBL_CONTAINER_OF(port, const struct pbl_gpio_stm32, port);
}

static const struct pbl_gpio_stm32 *prv_intc_port(const struct pbl_intc *intc) {
  return PBL_CONTAINER_OF(intc, const struct pbl_gpio_stm32_intc, intc)->port;
}

static void prv_field(const struct pbl_gpio_stm32 *gpio, uint32_t offset, uint32_t mask,
                      uint32_t value) {
  pbl_modifyl(mask, PBL_FIELD_PREP(mask, value), gpio->base + offset);
}

static int prv_configure(const struct pbl_gpio_port *port, uint8_t pin, uint32_t flags) {
  const struct pbl_gpio_stm32 *gpio = prv_port(port);
  uint32_t pupd = GPIO_PUPDR_NONE;
  int ret;

  if ((flags & (PBL_GPIO_INPUT | PBL_GPIO_OUTPUT)) == 0U) {
    return -ENOTSUP;
  }

  if ((flags & PBL_GPIO_PULL_UP) != 0U) {
    pupd = GPIO_PUPDR_UP;
  } else if ((flags & PBL_GPIO_PULL_DOWN) != 0U) {
    pupd = GPIO_PUPDR_DOWN;
  }

  ret = prv_lock(&gpio->hwlock);
  if (ret != 0) {
    return ret;
  }

  prv_field(gpio, STM32_GPIO_PUPDR_OFFSET, GPIO_PUPDR_MASK(pin), pupd);
  if ((flags & PBL_GPIO_OUTPUT) != 0U) {
    if ((flags & PBL_GPIO_OUTPUT_INIT_HIGH) != 0U) {
      pbl_writel(GPIO_BSRR_SET(pin), gpio->base + STM32_GPIO_BSRR_OFFSET);
    } else if ((flags & PBL_GPIO_OUTPUT_INIT_LOW) != 0U) {
      pbl_writel(GPIO_BSRR_RESET(pin), gpio->base + STM32_GPIO_BSRR_OFFSET);
    }
    prv_field(gpio, STM32_GPIO_OTYPER_OFFSET, PBL_BIT(pin),
              (flags & PBL_GPIO_OPEN_DRAIN) != 0U ? 1U : 0U);
    prv_field(gpio, STM32_GPIO_MODER_OFFSET, GPIO_MODER_MASK(pin), GPIO_MODER_OUTPUT);
  } else {
    prv_field(gpio, STM32_GPIO_MODER_OFFSET, GPIO_MODER_MASK(pin), GPIO_MODER_INPUT);
  }
  prv_unlock(&gpio->hwlock);

  return 0;
}

static int prv_get(const struct pbl_gpio_port *port, uint8_t pin) {
  return (pbl_readl(prv_port(port)->base + STM32_GPIO_IDR_OFFSET) & PBL_BIT(pin)) != 0U;
}

static int prv_set(const struct pbl_gpio_port *port, uint8_t pin, bool level) {
  pbl_writel(level ? GPIO_BSRR_SET(pin) : GPIO_BSRR_RESET(pin),
             prv_port(port)->base + STM32_GPIO_BSRR_OFFSET);

  return 0;
}

const struct pbl_gpio_port_ops pbl_gpio_stm32_ops = {
  .configure = prv_configure,
  .get = prv_get,
  .set = prv_set,
};

// The register selecting the port of a line, four lines each, and the field of the line in it
static uintptr_t prv_exticr(const struct pbl_gpio_stm32 *gpio, uint32_t hwirq) {
  return gpio->syscfg + gpio->exticr + (hwirq / 4U) * 4U;
}

static uint32_t prv_exticr_mask(const struct pbl_gpio_stm32 *gpio, uint32_t hwirq) {
  return (uint32_t)gpio->exticr_mask
         << ((hwirq % 4U) * (uint32_t)PBL_POPCOUNT((uint32_t)gpio->exticr_mask));
}

static bool prv_routed(const struct pbl_gpio_stm32 *gpio, uint32_t hwirq) {
  uint32_t mask = prv_exticr_mask(gpio, hwirq);

  return PBL_FIELD_GET(mask, pbl_readl(prv_exticr(gpio, hwirq))) == PORT_INDEX(gpio->base);
}

// The state of the lines, shared by the ports: the class takes a line one of them holds as busy
struct pbl_intc_line pbl_gpio_stm32_intc_lines[STM32_GPIO_NUM_PINS];
uint32_t pbl_gpio_stm32_intc_enabled[1];

// The port each line serves, which its interrupt goes to
const struct pbl_intc *pbl_gpio_stm32_intc_owners[STM32_GPIO_NUM_PINS];

static struct pbl_irq_spec prv_line(const struct pbl_gpio_stm32 *gpio, uint32_t hwirq,
                                    uint32_t type) {
  return (struct pbl_irq_spec)PBL_IRQ_SPEC(gpio->exti, (uint16_t)hwirq, (uint8_t)type);
}

static void prv_line_isr(void *arg) {
  const struct pbl_intc *const *owner = arg;

  pbl_intc_dispatch(*owner, (uint32_t)(owner - pbl_gpio_stm32_intc_owners));
}

// Line n of the EXTI serves pin n of the port taking it, which the routing then selects
static int prv_intc_configure(const struct pbl_intc *intc, uint32_t hwirq, uint32_t type) {
  const struct pbl_gpio_stm32 *gpio = prv_intc_port(intc);
  struct pbl_irq_spec line = prv_line(gpio, hwirq, type);
  uint32_t mask = prv_exticr_mask(gpio, hwirq);
  int ret;

  if ((type & (PBL_IRQ_TYPE_LEVEL_HIGH | PBL_IRQ_TYPE_LEVEL_LOW)) != 0U) {
    return -ENOTSUP;
  }

  ret = pbl_intc_request(&line, prv_line_isr, (void *)&pbl_gpio_stm32_intc_owners[hwirq]);
  if (ret != 0) {
    return ret;
  }

  ret = prv_lock(&gpio->hwlock);
  if (ret != 0) {
    (void)pbl_intc_free(&line);
    return ret;
  }
  pbl_modifyl(mask, PBL_FIELD_PREP(mask, PORT_INDEX(gpio->base)), prv_exticr(gpio, hwirq));
  prv_unlock(&gpio->hwlock);

  return 0;
}

// The other core may have routed the line to another port since
static int prv_intc_enable(const struct pbl_intc *intc, uint32_t hwirq) {
  const struct pbl_gpio_stm32 *gpio = prv_intc_port(intc);
  struct pbl_irq_spec line = prv_line(gpio, hwirq, 0U);

  if (!prv_routed(gpio, hwirq)) {
    return -EBUSY;
  }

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

#ifdef CONFIG_SOC_STM32_HAS_WAKEUP_PINS
// Only the lines on a wakeup pin wake the SoC from Standby
static int prv_intc_set_wake(const struct pbl_intc *intc, uint32_t hwirq, uint32_t type) {
  return pbl_soc_stm32h7_wakeup_pin_set(prv_intc_port(intc)->base, hwirq, type);
}
#endif

const struct pbl_intc_ops pbl_gpio_stm32_intc_ops = {
  .configure = prv_intc_configure,
  .enable = prv_intc_enable,
  .disable = prv_intc_disable,
#ifdef CONFIG_SOC_STM32_HAS_WAKEUP_PINS
  .set_wake = prv_intc_set_wake,
#endif
  .free = prv_intc_free,
  .clear_pending = prv_intc_clear_pending,
};

int pbl_gpio_stm32_init(const struct pbl_device *dev) {
  const struct pbl_gpio_stm32 *gpio = PBL_CONTAINER_OF(dev, const struct pbl_gpio_stm32, port.dev);
  int ret;

#ifdef CONFIG_REGULATOR
  ret = pbl_regulator_enable(gpio->supply);
  if (ret != 0) {
    return ret;
  }
#endif

  ret = pbl_clk_enable(&gpio->clk);
  if (ret != 0) {
    return ret;
  }

  return pbl_clk_enable(&gpio->syscfg_clk);
}

#include PBL_DT_INSTANCES(st_stm32g431_pinctrl_gpio)
