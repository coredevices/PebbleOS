/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

#include "pinctrl_f4.h"

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#include <hardware/stm32_gpio.h>

#define MODE_GPIO 0x00U

#define OUTPUT_MSK (PBL_PINCTRL_STM32F4_OUTPUT_LOW | PBL_PINCTRL_STM32F4_OUTPUT_HIGH)

static uint16_t s_held_ports;

static void prv_f4_field(uintptr_t reg, uint32_t mask, uint32_t value) {
  pbl_modifyl(mask, PBL_FIELD_PREP(mask, value), reg);
}

static int prv_output(const struct pbl_pinctrl_stm32 *ctrl, uint32_t pin) {
  uint32_t port = PBL_FIELD_GET(PBL_PINCTRL_STM32_PORT_MSK, pin);
  uint32_t line = PBL_FIELD_GET(PBL_PINCTRL_STM32_LINE_MSK, pin);
  uintptr_t base;
  int ret;

  if (port >= PBL_PINCTRL_STM32_NUM_PORTS) {
    return -EINVAL;
  }

  ret = pbl_clk_enable(&ctrl->clks[port]);
  if (ret != 0) {
    return ret;
  }

  base = ctrl->base + port * STM32_GPIO_PORT_SIZE;
  pbl_writel(
      (pin & PBL_PINCTRL_STM32F4_OUTPUT_HIGH) != 0U ? GPIO_BSRR_SET(line) : GPIO_BSRR_RESET(line),
      base + STM32_GPIO_BSRR_OFFSET);
  prv_f4_field(base + STM32_GPIO_OTYPER_OFFSET, PBL_BIT(line),
               (pin & PBL_PINCTRL_STM32_OD) != 0U ? 1U : 0U);
  prv_f4_field(base + STM32_GPIO_OSPEEDR_OFFSET, GPIO_OSPEEDR_MASK(line),
               PBL_FIELD_GET(PBL_PINCTRL_STM32_SPEED_MSK, pin));
  prv_f4_field(base + STM32_GPIO_PUPDR_OFFSET, GPIO_PUPDR_MASK(line),
               PBL_FIELD_GET(PBL_PINCTRL_STM32_PUPD_MSK, pin));
  prv_f4_field(base + STM32_GPIO_MODER_OFFSET, GPIO_MODER_MASK(line), GPIO_MODER_OUTPUT);

  return 0;
}

static int prv_f4_configure(const struct pbl_pinctrl_controller *ctrl, const uint32_t *pins,
                            uint8_t num_pins, uintptr_t reg) {
  const struct pbl_pinctrl_stm32 *stm32 =
      PBL_CONTAINER_OF(ctrl, const struct pbl_pinctrl_stm32, ctrl);

  for (uint8_t i = 0U; i < num_pins; i++) {
    uint32_t port = PBL_FIELD_GET(PBL_PINCTRL_STM32_PORT_MSK, pins[i]);
    int ret;

    if (PBL_FIELD_GET(PBL_PINCTRL_STM32_MODE_MSK, pins[i]) == MODE_GPIO &&
        (pins[i] & OUTPUT_MSK) != 0U) {
      ret = prv_output(stm32, pins[i]);
    } else {
      ret = pbl_pinctrl_stm32_ops.configure(ctrl, &pins[i], 1U, reg);
    }
    if (ret != 0) {
      return ret;
    }

    // One clock reference per port, not per selection
    if ((s_held_ports & PBL_BIT(port)) != 0U) {
      (void)pbl_clk_disable(&stm32->clks[port]);
    } else {
      s_held_ports |= (uint16_t)PBL_BIT(port);
    }
  }

  return 0;
}

static int prv_f4_get(const struct pbl_pinctrl_controller *ctrl, uint16_t pad, uint32_t *val) {
  return pbl_pinctrl_stm32_ops.get(ctrl, pad, val);
}

const struct pbl_pinctrl_controller_ops pbl_pinctrl_stm32f4_ops = {
  .configure = prv_f4_configure,
  .get = prv_f4_get,
};

#define PBL_PINCTRL_STM32F4_DT_STATE(sym, ...)        \
  static const uint32_t sym##_pins[] = {__VA_ARGS__}; \
  const struct pbl_pinctrl_state sym = {              \
    .ctrl = STM32_PINCTRL,                            \
    .pins = sym##_pins,                               \
    .num_pins = PBL_ARRAY_SIZE(sym##_pins),           \
  }

#include PBL_DT_INSTANCES(st_stm32f429_pinctrl_pinctrl_controller)
#include PBL_DT_INSTANCES(st_stm32f429_pinctrl_pinctrl)
