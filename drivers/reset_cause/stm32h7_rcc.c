/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/reset_cause/driver.h>
#include <pbl/drivers/reset_cause/stm32h7_rcc.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#include <hardware/stm32h7_rcc.h>

static inline uintptr_t prv_base(const struct pbl_reset_cause *rc) {
  return PBL_CONTAINER_OF(rc, const struct pbl_reset_cause_stm32h7_rcc, rc)->base;
}

static int prv_read(const struct pbl_reset_cause *rc, pbl_reset_cause_t *causes) {
  uint32_t rsr = pbl_readl(prv_base(rc) + STM32H7_RCC_RSR_OFFSET);

  *causes = 0U;
  if ((rsr & RCC_RSR_PORRSTF) != 0U) {
    *causes |= PBL_RESET_CAUSE_POWER_ON;
  }
  if ((rsr & RCC_RSR_BORRSTF) != 0U) {
    *causes |= PBL_RESET_CAUSE_BROWN_OUT;
  }
  if ((rsr & RCC_RSR_PINRSTF) != 0U) {
    *causes |= PBL_RESET_CAUSE_PIN;
  }
  if ((rsr & RCC_RSR_SFT1RSTF) != 0U) {
    *causes |= PBL_RESET_CAUSE_SOFTWARE;
  }
  if ((rsr & (RCC_RSR_IWDG1RSTF | RCC_RSR_WWDG1RSTF)) != 0U) {
    *causes |= PBL_RESET_CAUSE_WATCHDOG;
  }
  if ((rsr & RCC_RSR_LPWR1RSTF) != 0U) {
    *causes |= PBL_RESET_CAUSE_LOW_POWER;
  }

  return 0;
}

static int prv_clear(const struct pbl_reset_cause *rc) {
  pbl_modifyl(0U, RCC_RSR_RMVF, prv_base(rc) + STM32H7_RCC_RSR_OFFSET);

  return 0;
}

const struct pbl_reset_cause_ops pbl_reset_cause_stm32h7_rcc_ops = {
  .read = prv_read,
  .clear = prv_clear,
};

#include PBL_DT_INSTANCES(st_stm32h743_rcc_reset_cause)
