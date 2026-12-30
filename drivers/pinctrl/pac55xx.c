/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/pinctrl/pac55xx.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#include <hardware/pac55xx_gpio.h>
#include <hardware/pac55xx_scc.h>

#define PINS_PER_PORT 8U

static const struct pbl_pinctrl_pac55xx *prv_ctrl(const struct pbl_pinctrl_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_pinctrl_pac55xx, ctrl);
}

static void prv_configure_pin(const struct pbl_pinctrl_pac55xx *pac, uint32_t cfg) {
  uint32_t port = PBL_FIELD_GET(PBL_PINCTRL_PAC55XX_PORT_MSK, cfg);
  uint32_t pin = PBL_FIELD_GET(PBL_PINCTRL_PAC55XX_PIN_MSK, cfg);
  uint32_t func = PBL_FIELD_GET(PBL_PINCTRL_PAC55XX_FUNC_MSK, cfg);
  uint32_t pull = PBL_FIELD_GET(PBL_PINCTRL_PAC55XX_PULL_MSK, cfg);
  uint32_t mode = PBL_FIELD_GET(PBL_PINCTRL_PAC55XX_MODE_MSK, cfg);
  uint32_t ds = 0U;
  uint32_t ds_mask = SCC_PXDS_ST(pin);
  uintptr_t gpio = pac->base + port * PAC55XX_GPIO_PORT_STRIDE;

  if ((cfg & PBL_PINCTRL_PAC55XX_DRIVE_SET) != 0U) {
    ds_mask |= SCC_PXDS_DS_MASK(pin);
    ds |= PBL_FIELD_GET(PBL_PINCTRL_PAC55XX_DRIVE_MSK, cfg) << (4U * pin);
  }
  if ((cfg & PBL_PINCTRL_PAC55XX_SCHMITT) != 0U) {
    ds |= SCC_PXDS_ST(pin);
  }
  if ((cfg & PBL_PINCTRL_PAC55XX_ANALOG) != 0U) {
    mode = GPIO_MODE_ANALOG;
  } else if (mode == 0U) {
    mode = (cfg & PBL_PINCTRL_PAC55XX_OUT_SET) != 0U ? GPIO_MODE_PUSH_PULL : GPIO_MODE_INPUT;
  }

  pbl_irq_lock();
  pbl_modifyl(PBL_BIT(pin), pull == 1U ? PBL_BIT(pin) : 0U,
              pac->scc + PAC55XX_SCC_PXPUEN_OFFSET(port));
  pbl_modifyl(PBL_BIT(pin), pull == 2U ? PBL_BIT(pin) : 0U,
              pac->scc + PAC55XX_SCC_PXPDEN_OFFSET(port));
  pbl_modifyl(ds_mask, ds, pac->scc + PAC55XX_SCC_PXDS_OFFSET(port));
  pbl_modifyl(SCC_PXMUXSEL_MASK(pin), func << (4U * pin),
              pac->scc + PAC55XX_SCC_PXMUXSEL_OFFSET(port));
  if ((cfg & PBL_PINCTRL_PAC55XX_OUT_SET) != 0U) {
    pbl_writel(PBL_BIT(pin),
               gpio + ((cfg & PBL_PINCTRL_PAC55XX_OUT_HIGH) != 0U ? PAC55XX_GPIO_DOSET_OFFSET
                                                                  : PAC55XX_GPIO_DOCLEAR_OFFSET));
  }
  pbl_modifyl(GPIO_MODE_MASK(pin), mode << (2U * pin), gpio + PAC55XX_GPIO_MODE_OFFSET);
  pbl_irq_unlock();
}

static int prv_configure(const struct pbl_pinctrl_controller *ctrl, const uint32_t *pins,
                         uint8_t num_pins, uintptr_t reg) {
  const struct pbl_pinctrl_pac55xx *pac = prv_ctrl(ctrl);

  for (uint8_t i = 0U; i < num_pins; i++) {
    prv_configure_pin(pac, pins[i]);
  }

  return 0;
}

// The mode of the pin, its pulls and its multiplexer selection
static int prv_get(const struct pbl_pinctrl_controller *ctrl, uint16_t pad, uint32_t *val) {
  const struct pbl_pinctrl_pac55xx *pac = prv_ctrl(ctrl);
  uint32_t port = pad / PINS_PER_PORT;
  uint32_t pin = pad % PINS_PER_PORT;

  if (pad >= ctrl->num_pads) {
    return -EINVAL;
  }

  *val = ((pbl_readl(pac->scc + PAC55XX_SCC_PXMUXSEL_OFFSET(port)) >> (4U * pin)) & 0x7U) |
         (((pbl_readl(pac->scc + PAC55XX_SCC_PXPUEN_OFFSET(port)) >> pin) & 1U) << 4) |
         (((pbl_readl(pac->scc + PAC55XX_SCC_PXPDEN_OFFSET(port)) >> pin) & 1U) << 5) |
         (((pbl_readl(pac->base + port * PAC55XX_GPIO_PORT_STRIDE + PAC55XX_GPIO_MODE_OFFSET) >>
            (2U * pin)) &
           0x3U)
          << 8);

  return 0;
}

const struct pbl_pinctrl_controller_ops pbl_pinctrl_pac55xx_ops = {
  .configure = prv_configure,
  .get = prv_get,
};

#define PBL_PINCTRL_PAC55XX_DT_STATE(sym, ...)        \
  static const uint32_t sym##_pins[] = {__VA_ARGS__}; \
  const struct pbl_pinctrl_state sym = {              \
    .ctrl = PAC55XX_PINCTRL,                          \
    .pins = sym##_pins,                               \
    .num_pins = PBL_ARRAY_SIZE(sym##_pins),           \
  }

#include PBL_DT_INSTANCES(qorvo_pac55723_pinctrl_pinctrl_controller)
#include PBL_DT_INSTANCES(qorvo_pac55723_pinctrl_pinctrl)
