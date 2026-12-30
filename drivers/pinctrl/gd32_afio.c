/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/pinctrl/gd32_afio.h>
#include <pbl/drivers/pinctrl/gd32e507_pins.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#include <hardware/gd32_gpio.h>

// Speed of a pin: the one set plus one, none for 50 MHz
#define SPEED_2MHZ  1U
#define SPEED_10MHZ 2U
#define SPEED_MAX   4U

static const struct pbl_pinctrl_gd32_afio *prv_ctrl(const struct pbl_pinctrl_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_pinctrl_gd32_afio, ctrl);
}

static int prv_clk_on(const struct pbl_clk *clk) {
  // The clock stays on, the block keeping the pin configured: it is enabled once
  if (pbl_clk_is_enabled(clk)) {
    return 0;
  }

  return pbl_clk_enable(clk);
}

static uint32_t prv_remap_field(uint32_t pin) {
  return pin & (PBL_PINCTRL_GD32_AFIO_REMAP_REG | PBL_PINCTRL_GD32_AFIO_REMAP_POS_MSK);
}

// The first remap of the peripheral that all the pins of the state on it share
static int prv_remap(const struct pbl_pinctrl_gd32_afio *ctrl, const uint32_t *pins,
                     uint8_t num_pins, uint8_t first) {
  uint32_t allowed = PBL_FIELD_GET(PBL_PINCTRL_GD32_AFIO_REMAP_ALLOWED_MSK, pins[first]);
  uint32_t field = prv_remap_field(pins[first]);
  uint32_t pos = PBL_FIELD_GET(PBL_PINCTRL_GD32_AFIO_REMAP_POS_MSK, pins[first]);
  uint32_t mask = ((pins[first] & PBL_PINCTRL_GD32_AFIO_REMAP_WIDE) != 0U ? 0x3U : 0x1U) << pos;
  uint32_t value = 0U;
  uintptr_t reg;
  int ret;

  for (uint8_t i = 0U; i < num_pins; i++) {
    uint32_t other = PBL_FIELD_GET(PBL_PINCTRL_GD32_AFIO_REMAP_ALLOWED_MSK, pins[i]);

    if (other == 0U || prv_remap_field(pins[i]) != field) {
      continue;
    }
    // An earlier pin already set the field
    if (i < first) {
      return 0;
    }
    allowed &= other;
  }

  if (allowed == 0U) {
    return -EINVAL;
  }
  while ((allowed & PBL_BIT(value)) == 0U) {
    value++;
  }

  ret = prv_clk_on(&ctrl->afio_clk);
  if (ret != 0) {
    return ret;
  }

  pbl_irq_lock();
  if ((pins[first] & PBL_PINCTRL_GD32_AFIO_REMAP_REG) != 0U) {
    reg = ctrl->afio + GD32_AFIO_PCF1_OFFSET;
    pbl_modifyl(mask, value << pos, reg);
  } else {
    reg = ctrl->afio + GD32_AFIO_PCF0_OFFSET;
    pbl_modifyl(mask, (value << pos) | AFIO_PCF0_SWJ_CFG_MASK, reg);
  }
  pbl_irq_unlock();

  return 0;
}

static int prv_configure_pin(const struct pbl_pinctrl_gd32_afio *ctrl, uint32_t pin) {
  uint32_t port = PBL_FIELD_GET(PBL_PINCTRL_GD32_AFIO_PORT_MSK, pin);
  uint32_t line = PBL_FIELD_GET(PBL_PINCTRL_GD32_AFIO_PIN_MSK, pin);
  uint32_t mode = PBL_FIELD_GET(PBL_PINCTRL_GD32_AFIO_MODE_MSK, pin);
  uint32_t afcfg = PBL_FIELD_GET(PBL_PINCTRL_GD32_AFIO_AFCFG_MSK, pin);
  uint32_t pull = PBL_FIELD_GET(PBL_PINCTRL_GD32_AFIO_PULL_MSK, pin);
  uint32_t speed = PBL_FIELD_GET(PBL_PINCTRL_GD32_AFIO_SPEED_MSK, pin);
  bool out = (pin & PBL_PINCTRL_GD32_AFIO_OUT_SET) != 0U;
  uintptr_t base;
  uintptr_t pcf;
  uint32_t ctl;
  int ret;

  if (port >= ctrl->num_ports) {
    return -EINVAL;
  }

  // A port the tree leaves disabled has no clock, and no pin to route
  if (!pbl_clk_is_connected(&ctrl->clks[port])) {
    return -ENODEV;
  }

  if (mode == PBL_PINCTRL_GD32_AFIO_ALTERNATE && (pin & PBL_PINCTRL_GD32_AFIO_IN) != 0U) {
    mode = PBL_PINCTRL_GD32_AFIO_INPUT;
  }

  if (mode == PBL_PINCTRL_GD32_AFIO_ANALOG) {
    ctl = GPIO_CTL_MD_INPUT | GPIO_CTL_IN_ANALOG;
  } else if (mode == PBL_PINCTRL_GD32_AFIO_INPUT || (mode == PBL_PINCTRL_GD32_AFIO_GPIO && !out)) {
    ctl = GPIO_CTL_MD_INPUT | (pull != 0U ? GPIO_CTL_IN_PULL : GPIO_CTL_IN_FLOATING);
  } else {
    if (speed == SPEED_2MHZ) {
      ctl = GPIO_CTL_MD_OUT_2MHZ;
    } else if (speed == SPEED_10MHZ) {
      ctl = GPIO_CTL_MD_OUT_10MHZ;
    } else {
      ctl = GPIO_CTL_MD_OUT_50MHZ;
    }
    if (mode == PBL_PINCTRL_GD32_AFIO_ALTERNATE) {
      ctl |= GPIO_CTL_OUT_AF;
    }
    if ((pin & PBL_PINCTRL_GD32_AFIO_OD) != 0U) {
      ctl |= GPIO_CTL_OUT_OD;
    }
  }

  ret = prv_clk_on(&ctrl->clks[port]);
  if (ret != 0) {
    return ret;
  }
  ret = prv_clk_on(&ctrl->afio_clk);
  if (ret != 0) {
    return ret;
  }

  base = ctrl->base + port * GD32_GPIO_PORT_SIZE;
  pcf = ctrl->afio + GD32_AFIO_PCF_OFFSET(port);

  pbl_irq_lock();
  // Ports without functions of their own have no field to clear
  if (PBL_FIELD_GET(AFIO_PCF_AFCFG_MASK(line), pbl_readl(pcf)) != afcfg) {
    pbl_modifyl(AFIO_PCF_AFCFG_MASK(line), afcfg << (2U * line), pcf);
  }
  // The output register holds the pull of an input, the level of an output
  if ((ctl & 0x3U) == GPIO_CTL_MD_INPUT) {
    if (pull != 0U) {
      pbl_writel(PBL_BIT(line), base + (pull == 1U ? GD32_GPIO_BOP_OFFSET : GD32_GPIO_BC_OFFSET));
    }
  } else if (out) {
    pbl_writel(PBL_BIT(line),
               base + ((pin & PBL_PINCTRL_GD32_AFIO_OUT_HIGH) != 0U ? GD32_GPIO_BOP_OFFSET
                                                                    : GD32_GPIO_BC_OFFSET));
  }
  pbl_modifyl(PBL_BIT(line), speed == SPEED_MAX ? PBL_BIT(line) : 0U, base + GD32_GPIO_SPD_OFFSET);
  pbl_modifyl(GPIO_CTL_MASK(line), ctl << GPIO_CTL_SHIFT(line), base + GD32_GPIO_CTL_OFFSET(line));
  pbl_irq_unlock();

  // The external memory controller holds the pin of its NADV until disconnected from it
  if ((pin & PBL_PINCTRL_GD32_AFIO_NADV_OFF) != 0U) {
    ret = prv_clk_on(&ctrl->afio_clk);
    if (ret != 0) {
      return ret;
    }

    pbl_irq_lock();
    pbl_modifyl(0U, AFIO_PCF1_EXMC_NADV, ctrl->afio + GD32_AFIO_PCF1_OFFSET);
    pbl_irq_unlock();
  }

  return 0;
}

static int prv_configure(const struct pbl_pinctrl_controller *ctrl, const uint32_t *pins,
                         uint8_t num_pins, uintptr_t reg) {
  const struct pbl_pinctrl_gd32_afio *gd32 = prv_ctrl(ctrl);
  int ret;

  for (uint8_t i = 0U; i < num_pins; i++) {
    if ((pins[i] & PBL_PINCTRL_GD32_AFIO_REMAP_ALLOWED_MSK) != 0U) {
      ret = prv_remap(gd32, pins, num_pins, i);
      if (ret != 0) {
        return ret;
      }
    }

    ret = prv_configure_pin(gd32, pins[i]);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

#ifdef CONFIG_PINCTRL_SHELL
// The mode and configuration of the pin, and its own alternate function field above them
static int prv_get(const struct pbl_pinctrl_controller *ctrl, uint16_t pad, uint32_t *val) {
  const struct pbl_pinctrl_gd32_afio *gd32 = prv_ctrl(ctrl);
  uint32_t port = pad / GD32_GPIO_NUM_PINS;
  uint32_t line = pad % GD32_GPIO_NUM_PINS;
  uintptr_t base;

  if (port >= gd32->num_ports || !pbl_clk_is_connected(&gd32->clks[port])) {
    return -EINVAL;
  }

  if (!pbl_clk_is_enabled(&gd32->clks[port]) || !pbl_clk_is_enabled(&gd32->afio_clk)) {
    return -ENODEV;
  }

  base = gd32->base + port * GD32_GPIO_PORT_SIZE;
  *val =
      ((pbl_readl(base + GD32_GPIO_CTL_OFFSET(line)) >> GPIO_CTL_SHIFT(line)) & 0xfU) |
      (PBL_FIELD_GET(AFIO_PCF_AFCFG_MASK(line), pbl_readl(gd32->afio + GD32_AFIO_PCF_OFFSET(port)))
       << 4);

  return 0;
}
#endif

const struct pbl_pinctrl_controller_ops pbl_pinctrl_gd32_afio_ops = {
  .configure = prv_configure,
#ifdef CONFIG_PINCTRL_SHELL
  .get = prv_get,
#endif
};

#define PBL_PINCTRL_GD32_AFIO_DT_STATE(sym, ...)      \
  static const uint32_t sym##_pins[] = {__VA_ARGS__}; \
  const struct pbl_pinctrl_state sym = {              \
    .ctrl = GD32_AFIO_PINCTRL,                        \
    .pins = sym##_pins,                               \
    .num_pins = PBL_ARRAY_SIZE(sym##_pins),           \
  }

#include PBL_DT_INSTANCES(gd_gd32e507_pinctrl_pinctrl_controller)
#include PBL_DT_INSTANCES(gd_gd32e507_pinctrl_pinctrl)
