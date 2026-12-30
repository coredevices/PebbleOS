/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree.h>
#include <pbl/drivers/regulator/max14690.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

// Configuration of LDO n, from 0: its enable, by register or by a pin
#define MAX14690_LDO_CFG(n)      (0x12U + 2U * (n))
#define MAX14690_LDO_CFG_EN_MASK PBL_GENMASK(2, 1)
#define MAX14690_LDO_CFG_EN_ON   PBL_FIELD_PREP(MAX14690_LDO_CFG_EN_MASK, 1U)
#define MAX14690_LDO_CFG_EN_OFF  PBL_FIELD_PREP(MAX14690_LDO_CFG_EN_MASK, 0U)

static int prv_set(const struct pbl_regulator *reg, uint8_t en) {
  const struct pbl_regulator_max14690 *rail =
      PBL_CONTAINER_OF(reg, const struct pbl_regulator_max14690, reg);

  return pbl_mfd_max14690_update(pbl_mfd_max14690_from_cell(&reg->dev),
                                 MAX14690_LDO_CFG(rail->rail - PBL_REGULATOR_MAX14690_LDO1),
                                 MAX14690_LDO_CFG_EN_MASK, en);
}

static int prv_enable(const struct pbl_regulator *reg) {
  return prv_set(reg, MAX14690_LDO_CFG_EN_ON);
}

static int prv_disable(const struct pbl_regulator *reg) {
  return prv_set(reg, MAX14690_LDO_CFG_EN_OFF);
}

const struct pbl_regulator_ops pbl_regulator_max14690_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
};

#include PBL_DT_INSTANCES(maxim_max14690_regulator)
