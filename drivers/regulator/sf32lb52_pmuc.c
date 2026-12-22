/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree.h>
#include <pbl/drivers/regulator/sf32lb52_pmuc.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#include <hardware/sf32lb52_pmuc.h>

static const struct pbl_regulator_sf32lb52_pmuc *prv_regulator(const struct pbl_regulator *reg) {
  return PBL_CONTAINER_OF(reg, const struct pbl_regulator_sf32lb52_pmuc, reg);
}

// Enable and pull-down bits of each regulator
static const struct {
  uint32_t en;
  uint32_t pd;
} s_ldos[] = {
  [PBL_REGULATOR_SF32LB52_PMUC_LDO18] = {PMUC_PERI_LDO_EN_LDO18, PMUC_PERI_LDO_LDO18_PD},
  [PBL_REGULATOR_SF32LB52_PMUC_LDO2] = {PMUC_PERI_LDO_EN_VDD33_LDO2, PMUC_PERI_LDO_VDD33_LDO2_PD},
  [PBL_REGULATOR_SF32LB52_PMUC_LDO3] = {PMUC_PERI_LDO_EN_VDD33_LDO3, PMUC_PERI_LDO_VDD33_LDO3_PD},
};

static int prv_enable(const struct pbl_regulator *reg) {
  const struct pbl_regulator_sf32lb52_pmuc *ldo = prv_regulator(reg);

  pbl_modifyl(s_ldos[ldo->id].pd, s_ldos[ldo->id].en, ldo->base + SF32LB52_PMUC_PERI_LDO_OFFSET);

  return 0;
}

static int prv_disable(const struct pbl_regulator *reg) {
  const struct pbl_regulator_sf32lb52_pmuc *ldo = prv_regulator(reg);

  pbl_modifyl(s_ldos[ldo->id].en | s_ldos[ldo->id].pd, ldo->pull_down ? s_ldos[ldo->id].pd : 0U,
              ldo->base + SF32LB52_PMUC_PERI_LDO_OFFSET);

  return 0;
}

const struct pbl_regulator_ops pbl_regulator_sf32lb52_pmuc_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_pmuc_regulator)
