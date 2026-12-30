/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/pinctrl/stm32.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#include <hardware/stm32_gpio.h>

// Modes of a pinmux cell
#define MODE_GPIO   0x00U
#define MODE_AF0    0x01U
#define MODE_ANALOG 0x11U

// Other cores share the registers on some SoCs: their hardware spinlock takes them, and locks
// interrupts, which alone protect them otherwise
static int prv_lock(const struct pbl_pinctrl_stm32 *ctrl) {
#ifdef CONFIG_HWSPINLOCK
  return pbl_hwspinlock_lock(&ctrl->hwlock);
#else
  (void)ctrl;
  pbl_irq_lock();

  return 0;
#endif
}

static void prv_unlock(const struct pbl_pinctrl_stm32 *ctrl) {
#ifdef CONFIG_HWSPINLOCK
  pbl_hwspinlock_unlock(&ctrl->hwlock);
#else
  (void)ctrl;
  pbl_irq_unlock();
#endif
}

static const struct pbl_pinctrl_stm32 *prv_ctrl(const struct pbl_pinctrl_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_pinctrl_stm32, ctrl);
}

static void prv_field(uintptr_t reg, uint32_t mask, uint32_t value) {
  pbl_modifyl(mask, PBL_FIELD_PREP(mask, value), reg);
}

static int prv_configure_pin(const struct pbl_pinctrl_stm32 *ctrl, uint32_t pin) {
  uint32_t mode = PBL_FIELD_GET(PBL_PINCTRL_STM32_MODE_MSK, pin);
  uint32_t port = PBL_FIELD_GET(PBL_PINCTRL_STM32_PORT_MSK, pin);
  uint32_t line = PBL_FIELD_GET(PBL_PINCTRL_STM32_LINE_MSK, pin);
  uint32_t moder;
  uintptr_t base;
  int ret;

  if (port >= ctrl->num_ports || mode > MODE_ANALOG) {
    return -EINVAL;
  }

  // A port the tree leaves disabled has no clock, and no pin to route
  if (!pbl_clk_is_connected(&ctrl->clks[port])) {
    return -ENODEV;
  }

  if (mode == MODE_ANALOG) {
    moder = GPIO_MODER_ANALOG;
  } else if (mode >= MODE_AF0) {
    moder = GPIO_MODER_AF;
  } else if ((pin & PBL_PINCTRL_STM32_OUT) != 0U) {
    moder = GPIO_MODER_OUTPUT;
  } else {
    moder = GPIO_MODER_INPUT;
  }

  // The clock stays on, the port keeping the pin configured: it is enabled once
  if (!pbl_clk_is_enabled(&ctrl->clks[port])) {
    ret = pbl_clk_enable(&ctrl->clks[port]);
    if (ret != 0) {
      return ret;
    }
  }

  base = ctrl->base + port * STM32_GPIO_PORT_SIZE;

  ret = prv_lock(ctrl);
  if (ret != 0) {
    return ret;
  }

  if (moder == GPIO_MODER_AF) {
    prv_field(base + STM32_GPIO_AFR_OFFSET(line), GPIO_AFR_MASK(line), mode - MODE_AF0);
  }
  prv_field(base + STM32_GPIO_OTYPER_OFFSET, PBL_BIT(line),
            (pin & PBL_PINCTRL_STM32_OD) != 0U ? 1U : 0U);
  prv_field(base + STM32_GPIO_OSPEEDR_OFFSET, GPIO_OSPEEDR_MASK(line),
            PBL_FIELD_GET(PBL_PINCTRL_STM32_SPEED_MSK, pin));
  prv_field(base + STM32_GPIO_PUPDR_OFFSET, GPIO_PUPDR_MASK(line),
            PBL_FIELD_GET(PBL_PINCTRL_STM32_PUPD_MSK, pin));
  if (moder == GPIO_MODER_OUTPUT) {
    pbl_writel(
        (pin & PBL_PINCTRL_STM32_OUT_HIGH) != 0U ? GPIO_BSRR_SET(line) : GPIO_BSRR_RESET(line),
        base + STM32_GPIO_BSRR_OFFSET);
  }
  prv_field(base + STM32_GPIO_MODER_OFFSET, GPIO_MODER_MASK(line), moder);
  prv_unlock(ctrl);

  return 0;
}

static int prv_configure(const struct pbl_pinctrl_controller *ctrl, const uint32_t *pins,
                         uint8_t num_pins, uintptr_t reg) {
  for (uint8_t i = 0U; i < num_pins; i++) {
    int ret = prv_configure_pin(prv_ctrl(ctrl), pins[i]);

    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

#ifdef CONFIG_PINCTRL_SHELL
// Pads are numbered 16 per port, from PA0
static int prv_get(const struct pbl_pinctrl_controller *ctrl, uint16_t pad, uint32_t *val) {
  const struct pbl_pinctrl_stm32 *stm32 = prv_ctrl(ctrl);
  uint32_t port = pad / STM32_GPIO_NUM_PINS;
  uint32_t line = pad % STM32_GPIO_NUM_PINS;
  uintptr_t base;

  if (port >= stm32->num_ports || !pbl_clk_is_connected(&stm32->clks[port])) {
    return -EINVAL;
  }

  if (!pbl_clk_is_enabled(&stm32->clks[port])) {
    return -ENODEV;
  }

  base = stm32->base + port * STM32_GPIO_PORT_SIZE;
  *val = PBL_FIELD_GET(GPIO_MODER_MASK(line), pbl_readl(base + STM32_GPIO_MODER_OFFSET)) |
         (PBL_FIELD_GET(GPIO_PUPDR_MASK(line), pbl_readl(base + STM32_GPIO_PUPDR_OFFSET)) << 2) |
         (PBL_FIELD_GET(GPIO_AFR_MASK(line), pbl_readl(base + STM32_GPIO_AFR_OFFSET(line))) << 4);

  return 0;
}
#endif

const struct pbl_pinctrl_controller_ops pbl_pinctrl_stm32_ops = {
  .configure = prv_configure,
#ifdef CONFIG_PINCTRL_SHELL
  .get = prv_get,
#endif
};

#define PBL_PINCTRL_STM32_DT_STATE(sym, ...)          \
  static const uint32_t sym##_pins[] = {__VA_ARGS__}; \
  const struct pbl_pinctrl_state sym = {              \
    .ctrl = STM32_PINCTRL,                            \
    .pins = sym##_pins,                               \
    .num_pins = PBL_ARRAY_SIZE(sym##_pins),           \
  }

#include PBL_DT_INSTANCES(st_stm32f429_pinctrl_pinctrl_controller)
#include PBL_DT_INSTANCES(st_stm32g431_pinctrl_pinctrl_controller)
#include PBL_DT_INSTANCES(st_stm32h743_pinctrl_pinctrl_controller)
#include PBL_DT_INSTANCES(st_stm32l562_pinctrl_pinctrl_controller)
#include PBL_DT_INSTANCES(st_stm32g431_pinctrl_pinctrl)
