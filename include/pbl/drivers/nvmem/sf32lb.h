/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/nvmem/driver.h>

/**
 * @defgroup drivers_nvmem_sf32lb SF32LB eFuse
 * @ingroup drivers_nvmem
 * @brief @ref drivers_nvmem provider of the SF32LB eFuse controller. Read-only.
 * @{
 */

/** @brief SF32LB eFuse controller. */
struct pbl_nvmem_sf32lb {
  /** NVMEM provider. */
  struct pbl_nvmem nvmem;
  /** Registers. */
  uintptr_t base;
  /** Clock. */
  struct pbl_clk clk;
  /** PMUC register of the HPSYS LDO voltage that reads raise, or 0 if reads need no boost. */
  uintptr_t vout;
  /** Voltage field of the register. */
  uint32_t vout_mask;
  /** Lowest voltage code to read at. */
  uint8_t vout_min;
  /** Whether the read strobe timing is set from the bus clock. */
  bool read_timing;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_nvmem_ops pbl_nvmem_sf32lb_ops;
extern const struct pbl_nvmem pbl_nvmem_sf32lb52_efuse;
extern const struct pbl_nvmem pbl_nvmem_sf32lb57_efuse;
extern const struct pbl_nvmem pbl_nvmem_sf32lb58_efuse;
/** @endcond */

/**
 * @brief Define the eFuse.
 *
 * @param sym Symbol.
 * @param _name Device name.
 * @param _base Registers.
 * @param _clk Clock, from PBL_CLK().
 * @param _pmuc PMUC registers.
 */
#define PBL_NVMEM_SF32LB52_DEFINE(sym, _name, _base, _clk, _pmuc)                                \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                  \
  PBL_DEVICE_INSTANCE(sym, struct pbl_nvmem_sf32lb, struct pbl_nvmem, nvmem) = {                 \
    .nvmem =                                                                                     \
        PBL_NVMEM_INIT(sym, _name, nullptr, nullptr, &pbl_nvmem_sf32lb_ops, SF32LB52_EFUSE_SIZE, \
                       SF32LB52_EFUSE_WORD_SIZE, SF32LB52_EFUSE_WORD_SIZE),                      \
    .base = (_base),                                                                             \
    .clk = _clk,                                                                                 \
    .vout = (_pmuc) + 0x94U,                                                                     \
    .vout_mask = 0xfU,                                                                           \
    .vout_min = 0xeU,                                                                            \
    .read_timing = true,                                                                         \
  }

/**
 * @brief Define the SF32LB58 eFuse, as for PBL_NVMEM_SF32LB52_DEFINE().
 */
#define PBL_NVMEM_SF32LB58_DEFINE(sym, _name, _base, _clk, _pmuc)                                \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                  \
  PBL_DEVICE_INSTANCE(sym, struct pbl_nvmem_sf32lb, struct pbl_nvmem, nvmem) = {                 \
    .nvmem =                                                                                     \
        PBL_NVMEM_INIT(sym, _name, nullptr, nullptr, &pbl_nvmem_sf32lb_ops, SF32LB52_EFUSE_SIZE, \
                       SF32LB52_EFUSE_WORD_SIZE, SF32LB52_EFUSE_WORD_SIZE),                      \
    .base = (_base),                                                                             \
    .clk = _clk,                                                                                 \
    .vout = (_pmuc) + 0x30U,                                                                     \
    .vout_mask = 0x1eU,                                                                          \
    .read_timing = true,                                                                         \
  }

#define PBL_NVMEM_SF32LB57_DEFINE(sym, _name, _base, _clk)                                       \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                  \
  PBL_DEVICE_INSTANCE(sym, struct pbl_nvmem_sf32lb, struct pbl_nvmem, nvmem) = {                 \
    .nvmem =                                                                                     \
        PBL_NVMEM_INIT(sym, _name, nullptr, nullptr, &pbl_nvmem_sf32lb_ops, SF32LB57_EFUSE_SIZE, \
                       SF32LB52_EFUSE_WORD_SIZE, SF32LB52_EFUSE_WORD_SIZE),                      \
    .base = (_base),                                                                             \
    .clk = _clk,                                                                                 \
  }

/** eFuse size: four 32-byte banks. */
#define SF32LB52_EFUSE_SIZE 128U
#define SF32LB57_EFUSE_SIZE 96U
/** eFuse read size and alignment. */
#define SF32LB52_EFUSE_WORD_SIZE 4U

/** @} */
