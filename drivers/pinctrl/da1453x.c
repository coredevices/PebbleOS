/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/pinctrl/da1453x.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#include <hardware/da1453x_crg_aon.h>
#include <hardware/da1453x_gpio.h>

static const struct pbl_pinctrl_da1453x *prv_ctrl(const struct pbl_pinctrl_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_pinctrl_da1453x, ctrl);
}

static int prv_configure_pin(const struct pbl_pinctrl_da1453x *da, uint32_t cfg) {
  uint32_t pin = PBL_FIELD_GET(PBL_PINCTRL_DA1453X_PIN_MSK, cfg);
  uint32_t pid = PBL_FIELD_GET(PBL_PINCTRL_DA1453X_PID_MSK, cfg);
  uint32_t pupd = PBL_FIELD_GET(PBL_PINCTRL_DA1453X_PUPD_MSK, cfg);
  int ret;

  // P0_0 resets the chip until its reset function is disabled
  if (pin == 0U) {
    ret = pbl_syscon_update_bits(da->crg_aon, DA1453X_CRG_AON_HWR_CTRL_OFFSET,
                                 CRG_AON_HWR_CTRL_DISABLE_HWR, CRG_AON_HWR_CTRL_DISABLE_HWR);
    if (ret != 0) {
      return ret;
    }
  }

  if ((cfg & PBL_PINCTRL_DA1453X_OUT_SET) != 0U) {
    pbl_writew((uint16_t)PBL_BIT(pin), da->base + ((cfg & PBL_PINCTRL_DA1453X_OUT_HIGH) != 0U
                                                       ? DA1453X_GPIO_SET_DATA_OFFSET
                                                       : DA1453X_GPIO_RESET_DATA_OFFSET));
  }
  pbl_writew((uint16_t)(PBL_FIELD_PREP(GPIO_MODE_PUPD_MASK, pupd) |
                        PBL_FIELD_PREP(GPIO_MODE_PID_MASK, pid)),
             da->base + DA1453X_GPIO_MODE_OFFSET(pin));

  return 0;
}

static int prv_configure(const struct pbl_pinctrl_controller *ctrl, const uint32_t *pins,
                         uint8_t num_pins, uintptr_t reg) {
  const struct pbl_pinctrl_da1453x *da = prv_ctrl(ctrl);
  int ret;

  for (uint8_t i = 0U; i < num_pins; i++) {
    ret = prv_configure_pin(da, pins[i]);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

static int prv_get(const struct pbl_pinctrl_controller *ctrl, uint16_t pad, uint32_t *val) {
  if (pad >= ctrl->num_pads) {
    return -EINVAL;
  }

  *val = pbl_readw(prv_ctrl(ctrl)->base + DA1453X_GPIO_MODE_OFFSET(pad));

  return 0;
}

const struct pbl_pinctrl_controller_ops pbl_pinctrl_da1453x_ops = {
  .configure = prv_configure,
  .get = prv_get,
};

#define PBL_PINCTRL_DA1453X_DT_STATE(sym, ...)        \
  static const uint32_t sym##_pins[] = {__VA_ARGS__}; \
  const struct pbl_pinctrl_state sym = {              \
    .ctrl = DA1453X_PINCTRL,                          \
    .pins = sym##_pins,                               \
    .num_pins = PBL_ARRAY_SIZE(sym##_pins),           \
  }

#include PBL_DT_INSTANCES(renesas_da14535_pinctrl_pinctrl_controller)
#include PBL_DT_INSTANCES(renesas_da14535_pinctrl_pinctrl)
