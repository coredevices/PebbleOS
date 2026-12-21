/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/nvmem/driver.h>

/**
 * @defgroup drivers_nvmem_rtc_backup RTC backup registers
 * @ingroup drivers_nvmem
 * @brief @ref drivers_nvmem provider of the backup registers of an RTC, 32-bit registers that
 * survive a reset.
 * @{
 */

/** @brief RTC backup registers. */
struct pbl_nvmem_rtc_backup {
  /** NVMEM provider. */
  struct pbl_nvmem nvmem;
  /** First backup register. */
  uintptr_t base;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_nvmem_ops pbl_nvmem_rtc_backup_ops;
/** @endcond */

/**
 * @brief Define the backup registers of an RTC.
 *
 * @param sym Symbol.
 * @param _name Device name.
 * @param _base First backup register.
 * @param _num Number of backup registers.
 */
#define PBL_NVMEM_RTC_BACKUP_DEFINE(sym, _name, _base, _num)                                \
  PBL_DEVICE_STATE_DEFINE(sym);                                                             \
  PBL_DEVICE_INSTANCE(sym, struct pbl_nvmem_rtc_backup, struct pbl_nvmem, nvmem) = {        \
    .nvmem = PBL_NVMEM_INIT(sym, _name, nullptr, nullptr, &pbl_nvmem_rtc_backup_ops,        \
                            (_num) * sizeof(uint32_t), sizeof(uint32_t), sizeof(uint32_t)), \
    .base = (_base),                                                                        \
  }

/**
 * @brief Define the backup registers of the SF32LB52 RTC.
 *
 * @param sym Symbol.
 * @param _name Device name.
 * @param _base RTC registers.
 */
#define PBL_NVMEM_SF32LB52_RTC_DEFINE(sym, _name, _base) \
  PBL_NVMEM_RTC_BACKUP_DEFINE(sym, _name, (_base) + 0x30U, 10U)

/**
 * @brief Define the backup registers of the SF32LB58 RTC.
 *
 * @param sym Symbol.
 * @param _name Device name.
 * @param _base RTC registers.
 */
#define PBL_NVMEM_SF32LB58_RTC_DEFINE(sym, _name, _base) \
  PBL_NVMEM_RTC_BACKUP_DEFINE(sym, _name, (_base) + 0x30U, 32U)

/**
 * @brief Define the backup registers of the QEMU RTC.
 *
 * @param sym Symbol.
 * @param _name Device name.
 * @param _base RTC registers.
 */
#define PBL_NVMEM_QEMU_RTC_DEFINE(sym, _name, _base) \
  PBL_NVMEM_RTC_BACKUP_DEFINE(sym, _name, (_base) + 0x40U, 16U)

/**
 * @brief Define the backup registers of the RP2350 RTC.
 *
 * @param sym Symbol.
 * @param _name Device name.
 * @param _base RTC registers.
 */
#define PBL_NVMEM_RP2350_RTC_DEFINE(sym, _name, _base) \
  PBL_NVMEM_RTC_BACKUP_DEFINE(sym, _name, (_base) + 0x00b0U, 8U)

/**
 * @brief Define the backup registers of the STM32F4 RTC.
 *
 * @param sym Symbol.
 * @param _name Device name.
 * @param _base RTC registers.
 */
#define PBL_NVMEM_STM32_RTC_DEFINE(sym, _name, _base) \
  PBL_NVMEM_RTC_BACKUP_DEFINE(sym, _name, (_base) + 0x50U, 20U)

/** @} */
