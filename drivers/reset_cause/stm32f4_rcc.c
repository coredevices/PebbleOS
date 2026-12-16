/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/reset_cause/driver.h>
#include <pbl/drivers/reset_cause/stm32f4_rcc.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#include <hardware/stm32f4_rcc.h>

static inline uintptr_t prv_base(const struct pbl_reset_cause *rc) {
  return PBL_CONTAINER_OF(rc, const struct pbl_reset_cause_stm32f4_rcc, rc)->base;
}

static int prv_read(const struct pbl_reset_cause *rc, pbl_reset_cause_t *causes) {
  uint32_t csr = pbl_readl(prv_base(rc) + STM32F4_RCC_CSR_OFFSET);

  *causes = 0U;
  if ((csr & RCC_CSR_PORRSTF) != 0U) {
    *causes |= PBL_RESET_CAUSE_POWER_ON;
  }
  if ((csr & RCC_CSR_BORRSTF) != 0U) {
    *causes |= PBL_RESET_CAUSE_BROWN_OUT;
  }
  if ((csr & RCC_CSR_PINRSTF) != 0U) {
    *causes |= PBL_RESET_CAUSE_PIN;
  }
  if ((csr & RCC_CSR_SFTRSTF) != 0U) {
    *causes |= PBL_RESET_CAUSE_SOFTWARE;
  }
  if ((csr & (RCC_CSR_IWDGRSTF | RCC_CSR_WWDGRSTF)) != 0U) {
    *causes |= PBL_RESET_CAUSE_WATCHDOG;
  }
  if ((csr & RCC_CSR_LPWRRSTF) != 0U) {
    *causes |= PBL_RESET_CAUSE_LOW_POWER;
  }

  return 0;
}

static int prv_clear(const struct pbl_reset_cause *rc) {
  pbl_modifyl(0U, RCC_CSR_RMVF, prv_base(rc) + STM32F4_RCC_CSR_OFFSET);

  return 0;
}

const struct pbl_reset_cause_ops pbl_reset_cause_stm32f4_rcc_ops = {
  .read = prv_read,
  .clear = prv_clear,
};

#include PBL_DT_INSTANCES(st_stm32f42xx_rcc_reset_cause)
