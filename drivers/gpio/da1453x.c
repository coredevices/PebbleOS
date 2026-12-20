/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/gpio/da1453x.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/da1453x_crg_aon.h>
#include <hardware/da1453x_gpio.h>

static const struct pbl_gpio_da1453x *prv_port(const struct pbl_gpio_port *port) {
  return PBL_CONTAINER_OF(port, const struct pbl_gpio_da1453x, port);
}

static int prv_configure(const struct pbl_gpio_port *port, uint8_t pin, uint32_t flags) {
  const struct pbl_gpio_da1453x *gpio = prv_port(port);
  uint32_t pupd;
  int ret;

  if ((flags & PBL_GPIO_OUTPUT) != 0U) {
    if ((flags & PBL_GPIO_OPEN_DRAIN) != 0U) {
      return -ENOTSUP;
    }
    pupd = GPIO_MODE_PUPD_OUTPUT;
  } else if ((flags & PBL_GPIO_PULL_UP) != 0U) {
    pupd = GPIO_MODE_PUPD_PULLUP;
  } else if ((flags & PBL_GPIO_PULL_DOWN) != 0U || (flags & PBL_GPIO_INPUT) == 0U) {
    // The reset state, as close to disconnected as the pad gets
    pupd = GPIO_MODE_PUPD_PULLDOWN;
  } else {
    pupd = GPIO_MODE_PUPD_INPUT;
  }

  // P0_0 resets the chip until its reset function is disabled
  if (pin == 0U) {
    ret = pbl_syscon_update_bits(gpio->crg_aon, DA1453X_CRG_AON_HWR_CTRL_OFFSET,
                                 CRG_AON_HWR_CTRL_DISABLE_HWR, CRG_AON_HWR_CTRL_DISABLE_HWR);
    if (ret != 0) {
      return ret;
    }
  }

  if ((flags & PBL_GPIO_OUTPUT_INIT_HIGH) != 0U) {
    pbl_writew((uint16_t)PBL_BIT(pin), gpio->base + DA1453X_GPIO_SET_DATA_OFFSET);
  } else if ((flags & PBL_GPIO_OUTPUT_INIT_LOW) != 0U) {
    pbl_writew((uint16_t)PBL_BIT(pin), gpio->base + DA1453X_GPIO_RESET_DATA_OFFSET);
  }

  pbl_writew((uint16_t)(PBL_FIELD_PREP(GPIO_MODE_PUPD_MASK, pupd) |
                        PBL_FIELD_PREP(GPIO_MODE_PID_MASK, GPIO_MODE_PID_GPIO)),
             gpio->base + DA1453X_GPIO_MODE_OFFSET(pin));

  return 0;
}

static int prv_get(const struct pbl_gpio_port *port, uint8_t pin) {
  return (pbl_readw(prv_port(port)->base + DA1453X_GPIO_DATA_OFFSET) & PBL_BIT(pin)) != 0U;
}

static int prv_set(const struct pbl_gpio_port *port, uint8_t pin, bool level) {
  pbl_writew((uint16_t)PBL_BIT(pin),
             prv_port(port)->base +
                 (level ? DA1453X_GPIO_SET_DATA_OFFSET : DA1453X_GPIO_RESET_DATA_OFFSET));

  return 0;
}

static int prv_get_multiple(const struct pbl_gpio_port *port, uint8_t bank, uint32_t mask,
                            uint32_t *bits) {
  *bits = pbl_readw(prv_port(port)->base + DA1453X_GPIO_DATA_OFFSET);

  return 0;
}

static int prv_set_multiple(const struct pbl_gpio_port *port, uint8_t bank, uint32_t mask,
                            uint32_t bits) {
  const struct pbl_gpio_da1453x *gpio = prv_port(port);

  pbl_writew((uint16_t)(bits & mask), gpio->base + DA1453X_GPIO_SET_DATA_OFFSET);
  pbl_writew((uint16_t)(~bits & mask), gpio->base + DA1453X_GPIO_RESET_DATA_OFFSET);

  return 0;
}

const struct pbl_gpio_port_ops pbl_gpio_da1453x_port_ops = {
  .configure = prv_configure,
  .get = prv_get,
  .set = prv_set,
  .get_multiple = prv_get_multiple,
  .set_multiple = prv_set_multiple,
};

#include PBL_DT_INSTANCES(renesas_da14535_pinctrl_gpio)
