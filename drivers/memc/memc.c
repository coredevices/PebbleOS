/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/memc/driver.h>

PBL_DEVICE_CLASS_DEFINE(pbl_memc_class, "memc");

int pbl_memc_get_burst(const struct pbl_memc *memc, uintptr_t addr, struct pbl_memc_burst *burst) {
  if (memc->ops == nullptr || memc->ops->get_burst == nullptr) {
    return -ENOTSUP;
  }

  return memc->ops->get_burst(memc, addr, burst);
}

int pbl_memc_set_burst(const struct pbl_memc *memc, uintptr_t addr, bool enable) {
  if (memc->ops == nullptr || memc->ops->set_burst == nullptr) {
    return -ENOTSUP;
  }

  return memc->ops->set_burst(memc, addr, enable);
}

int pbl_memc_pm_suspend(const struct pbl_memc *memc) {
  if (memc->ops == nullptr || memc->ops->pm_suspend == nullptr) {
    return -ENOTSUP;
  }

  return memc->ops->pm_suspend(memc);
}

void pbl_memc_pm_resume(const struct pbl_memc *memc) {
  memc->ops->pm_resume(memc);
}
