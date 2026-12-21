/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/pinctrl/sf32lb58.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#include <hardware/sf32lb58_pinmux.h>

#define PAD_MSK                                                                           \
  (PINMUX_PAD_FSEL_MASK | PINMUX_PAD_PE | PINMUX_PAD_PS | PINMUX_PAD_IE | PINMUX_PAD_IS | \
   PINMUX_PAD_SR | PINMUX_PAD_DS_MASK)

const struct pbl_pinctrl_sf32lb58_port
    pbl_pinctrl_sf32lb58_hpsys_ports[PBL_PINCTRL_SF32LB58__HPSYS_NUM_PORTS] = {
      {PBL_PINCTRL_SF32LB58_PORT_SA, 20U, SF32LB58_PINMUX_PAD_SA_OFFSET},
      {PBL_PINCTRL_SF32LB58_PORT_SB, 20U, SF32LB58_PINMUX_PAD_SB_OFFSET},
      {PBL_PINCTRL_SF32LB58_PORT_PA, 94U, SF32LB58_PINMUX_PAD_PA_OFFSET},
};

const struct pbl_pinctrl_sf32lb58_port
    pbl_pinctrl_sf32lb58_lpsys_ports[PBL_PINCTRL_SF32LB58__LPSYS_NUM_PORTS] = {
      {PBL_PINCTRL_SF32LB58_PORT_SC, 6U, SF32LB58_PINMUX_PAD_SC_OFFSET},
      {PBL_PINCTRL_SF32LB58_PORT_PB, 60U, SF32LB58_PINMUX_PAD_PB_OFFSET},
};

static const struct pbl_pinctrl_sf32lb58 *prv_ctrl(const struct pbl_pinctrl_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_pinctrl_sf32lb58, ctrl);
}

static int prv_configure_pin(const struct pbl_pinctrl_sf32lb58 *ctrl, uint32_t pin, uint32_t mask) {
  uint32_t port = PBL_FIELD_GET(PBL_PINCTRL_SF32LB58_PORT_MSK, pin);
  uint32_t pad = PBL_FIELD_GET(PBL_PINCTRL_SF32LB58_PAD_MSK, pin);

  for (uint8_t i = 0U; i < ctrl->num_ports; i++) {
    if (ctrl->ports[i].port != port) {
      continue;
    }
    if (pad >= ctrl->ports[i].num_pads) {
      return -EINVAL;
    }

    // The pad options are encoded where the pad register has them
    mask &= PAD_MSK;
    pbl_modifyl(mask, pin & mask, ctrl->base + ctrl->ports[i].offset + pad * 4U);

    return 0;
  }

  return -EINVAL;
}

static int prv_configure(const struct pbl_pinctrl_controller *ctrl, const uint32_t *pins,
                         uint8_t num_pins, uintptr_t reg) {
  for (uint8_t i = 0U; i < num_pins; i++) {
    int ret = prv_configure_pin(prv_ctrl(ctrl), pins[i], PAD_MSK);

    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

#ifdef CONFIG_PINCTRL_SHELL
static int prv_get(const struct pbl_pinctrl_controller *ctrl, uint16_t pad, uint32_t *val) {
  const struct pbl_pinctrl_sf32lb58 *sf32lb = prv_ctrl(ctrl);

  for (uint8_t i = 0U; i < sf32lb->num_ports; i++) {
    if (pad < sf32lb->ports[i].num_pads) {
      *val = pbl_readl(sf32lb->base + sf32lb->ports[i].offset + pad * 4U);
      return 0;
    }
    pad -= sf32lb->ports[i].num_pads;
  }

  return -EINVAL;
}
#endif

int pbl_pinctrl_sf32lb58_modify(uint32_t pin, uint32_t mask) {
  const bool lpsys =
      PBL_FIELD_GET(PBL_PINCTRL_SF32LB58_PORT_MSK, pin) >= PBL_PINCTRL_SF32LB58_PORT_SC;

  return prv_configure_pin(prv_ctrl(lpsys ? SF32LB58_LPSYS_PINCTRL : SF32LB58_HPSYS_PINCTRL), pin,
                           mask);
}

const struct pbl_pinctrl_controller_ops pbl_pinctrl_sf32lb58_ops = {
  .configure = prv_configure,
#ifdef CONFIG_PINCTRL_SHELL
  .get = prv_get,
#endif
};

#define PRV_DT_STATE(sym, _ctrl, ...)                 \
  static const uint32_t sym##_pins[] = {__VA_ARGS__}; \
  const struct pbl_pinctrl_state sym = {              \
    .ctrl = _ctrl,                                    \
    .pins = sym##_pins,                               \
    .num_pins = PBL_ARRAY_SIZE(sym##_pins),           \
  }

#define PBL_PINCTRL_SF32LB58_HPSYS_DT_STATE(sym, ...) \
  PRV_DT_STATE(sym, SF32LB58_HPSYS_PINCTRL, __VA_ARGS__)
#define PBL_PINCTRL_SF32LB58_LPSYS_DT_STATE(sym, ...) \
  PRV_DT_STATE(sym, SF32LB58_LPSYS_PINCTRL, __VA_ARGS__)

#include PBL_DT_INSTANCES(sifli_sf32lb58_hpsys_pinctrl_pinctrl_controller)
#include PBL_DT_INSTANCES(sifli_sf32lb58_hpsys_pinctrl_pinctrl)
#include PBL_DT_INSTANCES(sifli_sf32lb58_lpsys_pinctrl_pinctrl_controller)
#include PBL_DT_INSTANCES(sifli_sf32lb58_lpsys_pinctrl_pinctrl)
