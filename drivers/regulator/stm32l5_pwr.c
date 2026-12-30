/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/regulator/driver.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#include <hardware/stm32l5_pwr.h>

struct pbl_regulator_stm32l5_pwr {
  struct pbl_regulator reg;
  uintptr_t base;
  struct pbl_clk clk;
  uint32_t valid;
};

static const struct pbl_regulator_stm32l5_pwr *prv_pwr(const struct pbl_regulator *reg) {
  return PBL_CONTAINER_OF(reg, const struct pbl_regulator_stm32l5_pwr, reg);
}

// What a supply powers stays isolated until the supply is declared valid
static int prv_enable(const struct pbl_regulator *reg) {
  const struct pbl_regulator_stm32l5_pwr *pwr = prv_pwr(reg);
  int ret;

  ret = pbl_clk_enable(&pwr->clk);
  if (ret != 0) {
    return ret;
  }

  pbl_modifyl(0U, pwr->valid, pwr->base + STM32L5_PWR_CR2_OFFSET);

  return 0;
}

static int prv_disable(const struct pbl_regulator *reg) {
  const struct pbl_regulator_stm32l5_pwr *pwr = prv_pwr(reg);

  pbl_modifyl(pwr->valid, 0U, pwr->base + STM32L5_PWR_CR2_OFFSET);

  return pbl_clk_disable(&pwr->clk);
}

static const struct pbl_regulator_ops s_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
};

#define PBL_REGULATOR_STM32L5_PWR_VDDIO2 PWR_CR2_IOSV
#define PBL_REGULATOR_STM32L5_PWR_VDDUSB PWR_CR2_USV

#define PBL_REGULATOR_STM32L5_PWR_DEFINE(sym, _name, _base, _clk, _valid, _always_on)       \
  PBL_REGULATOR_STATE_DEFINE(sym);                                                          \
  PBL_DEVICE_INSTANCE(sym, struct pbl_regulator_stm32l5_pwr, struct pbl_regulator, reg) = { \
    .reg = PBL_REGULATOR_INIT(sym, _name, nullptr, &s_ops, 0U, _always_on),                 \
    .base = (_base),                                                                        \
    .clk = _clk,                                                                            \
    .valid = (_valid),                                                                      \
  }

#include PBL_DT_INSTANCES(st_stm32l5_pwr)
