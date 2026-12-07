/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/pinctrl/rp2350.h>
#include <pbl/drivers/reset.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#include <hardware/rp2350_io_bank0.h>
#include <hardware/rp2350_pads_bank0.h>
#include <hardware/rp2350_reg.h>

static const struct pbl_pinctrl_rp2350 *prv_ctrl(const struct pbl_pinctrl_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_pinctrl_rp2350, ctrl);
}

static int prv_ensure_unreset(const struct pbl_pinctrl_rp2350 *rp2350) {
  int ret;

  if (rp2350->state->unreset) {
    return 0;
  }

  ret = pbl_reset_init(&rp2350->rst_io);
  if (ret != 0) {
    return ret;
  }
  ret = pbl_reset_init(&rp2350->rst_pads);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_reset_deassert(&rp2350->rst_io);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_reset_deassert(&rp2350->rst_pads);
  if (ret != 0) {
    return ret;
  }

  rp2350->state->unreset = true;

  return 0;
}

static int prv_configure_pin(const struct pbl_pinctrl_rp2350 *rp2350, uint32_t pin_cfg) {
  uint32_t pin = PBL_FIELD_GET(PBL_PINCTRL_RP2350_PIN_MSK, pin_cfg);
  uint32_t func = PBL_FIELD_GET(PBL_PINCTRL_RP2350_FUNC_MSK, pin_cfg);
  uint32_t pull = PBL_FIELD_GET(PBL_PINCTRL_RP2350_PULL_MSK, pin_cfg);
  uint32_t drive = ((pin_cfg & PBL_PINCTRL_RP2350_DRIVE_SET) != 0U)
                       ? PBL_FIELD_GET(PBL_PINCTRL_RP2350_DRIVE_MSK, pin_cfg)
                       : PADS_BANK0_GPIO_DRIVE_4MA;
  uint32_t pad = PBL_FIELD_PREP(PADS_BANK0_GPIO_DRIVE_MASK, drive);

  if (pin >= rp2350->ctrl.num_pads) {
    return -EINVAL;
  }

  if (pull == 1U) {
    pad |= PADS_BANK0_GPIO_PUE;
  } else if (pull == 2U) {
    pad |= PADS_BANK0_GPIO_PDE;
  }
  if ((pin_cfg & PBL_PINCTRL_RP2350_INPUT_ENABLE) != 0U) {
    pad |= PADS_BANK0_GPIO_IE;
  }
  if ((pin_cfg & PBL_PINCTRL_RP2350_OUTPUT_DISABLE) != 0U) {
    pad |= PADS_BANK0_GPIO_OD;
  }
  if ((pin_cfg & PBL_PINCTRL_RP2350_SCHMITT_DISABLE) == 0U) {
    pad |= PADS_BANK0_GPIO_SCHMITT;
  }
  if ((pin_cfg & PBL_PINCTRL_RP2350_SLEW_FAST) != 0U) {
    pad |= PADS_BANK0_GPIO_SLEWFAST;
  }

  // Preserve pad isolation until FUNCSEL is selected so glitches do not reach the pin
  uintptr_t pad_reg = rp2350->pads_base + RP2350_PADS_BANK0_GPIO_OFFSET(pin);
  uint32_t iso = pbl_readl(pad_reg) & PADS_BANK0_GPIO_ISO;

  pbl_writel(pad | iso, pad_reg);
  pbl_modifyl(IO_BANK0_GPIO_CTRL_FUNCSEL_MASK,
              PBL_FIELD_PREP(IO_BANK0_GPIO_CTRL_FUNCSEL_MASK, func),
              rp2350->io_base + RP2350_IO_BANK0_GPIO_CTRL_OFFSET(pin));
  if (iso != 0U) {
    pbl_writel(PADS_BANK0_GPIO_ISO,
               rp2350->pads_base + RP2350_REG_ALIAS_CLR + RP2350_PADS_BANK0_GPIO_OFFSET(pin));
  }

  return 0;
}

static int prv_configure(const struct pbl_pinctrl_controller *ctrl, const uint32_t *pins,
                         uint8_t num_pins, uintptr_t reg) {
  const struct pbl_pinctrl_rp2350 *rp2350 = prv_ctrl(ctrl);
  int ret;

  ret = prv_ensure_unreset(rp2350);
  if (ret != 0) {
    return ret;
  }

  for (uint8_t i = 0U; i < num_pins; i++) {
    ret = prv_configure_pin(rp2350, pins[i]);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

static int prv_get(const struct pbl_pinctrl_controller *ctrl, uint16_t pad, uint32_t *val) {
  const struct pbl_pinctrl_rp2350 *rp2350 = prv_ctrl(ctrl);

  if (pad >= ctrl->num_pads) {
    return -EINVAL;
  }

  *val = pbl_readl(rp2350->pads_base + RP2350_PADS_BANK0_GPIO_OFFSET(pad)) |
         (PBL_FIELD_GET(IO_BANK0_GPIO_CTRL_FUNCSEL_MASK,
                        pbl_readl(rp2350->io_base + RP2350_IO_BANK0_GPIO_CTRL_OFFSET(pad)))
          << 16);

  return 0;
}

static int prv_init(const struct pbl_pinctrl_controller *ctrl) {
  return prv_ensure_unreset(prv_ctrl(ctrl));
}

int pbl_pinctrl_rp2350_configure_pin(uint32_t pin_cfg) {
  return prv_configure_pin(&pbl_pinctrl_rp2350_inst, pin_cfg);
}

const struct pbl_pinctrl_controller_ops pbl_pinctrl_rp2350_ops = {
  .init = prv_init,
  .configure = prv_configure,
  .get = prv_get,
};

#define PBL_PINCTRL_RP2350_DT_STATE(sym, ...)         \
  static const uint32_t sym##_pins[] = {__VA_ARGS__}; \
  const struct pbl_pinctrl_state sym = {              \
    .ctrl = RP2350_PINCTRL,                           \
    .pins = sym##_pins,                               \
    .num_pins = PBL_ARRAY_SIZE(sym##_pins),           \
  }

#include PBL_DT_INSTANCES(raspberrypi_rp2350a_pinctrl_pinctrl_controller)
#include PBL_DT_INSTANCES(raspberrypi_rp2350a_pinctrl_pinctrl)
