/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/mmc/driver.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/reset.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/sem.h>

/**
 * @defgroup drivers_mmc_pl18x ARM PL18x MMCI
 * @ingroup drivers_mmc
 * @brief @ref drivers_mmc host driver for the ARM PrimeCell MMCI, in its ST SDMMC variant.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define PBL_MMC_PL18X__MAX_BLOCKS 255U

struct pbl_mmc_pl18x_state {
  struct pbl_sem done;
  const struct pbl_mmc_data *data;
  uint32_t status;
  uint32_t clock_hz;
  uint32_t clkcr;
  bool busy;
};

struct pbl_mmc_pl18x {
  struct pbl_mmc_host host;
  struct pbl_mmc_pl18x_state *state;
  struct pbl_pinctrl pinctrl;
  struct pbl_clk clk;
  struct pbl_reset rst;
  uintptr_t base;
  pbl_irq_t irq;
  uint32_t periphid;
};

extern const struct pbl_mmc_host_ops pbl_mmc_pl18x_ops;
void pbl_mmc_pl18x_irq_handler(const struct pbl_mmc_pl18x *mmci);
/** @endcond */

/** Peripheral ID of the ST SDMMC variant. */
#define PBL_MMC_PL18X_PERIPHID_STM32_SDMMC 0x10153180U

/**
 * @brief Define a PL18x host.
 *
 * @param sym Symbol of the host.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt, a literal.
 * @param _clk Clock, a struct pbl_clk.
 * @param _rst Reset, a struct pbl_reset.
 * @param _pinctrl Pins, a pin state, or nullptr.
 * @param _periphid PrimeCell peripheral ID, which selects the variant.
 * @param _max_hz Highest card clock, in Hz.
 * @param _bus_width Data lines wired to the card: 1, 4 or 8.
 * @param _flags @c PBL_MMC_CAP_* flags.
 * @param _cd_debounce_ms Time the card detect pin stays unchanged before its listeners hear of
 *                        it, in ms.
 * @param ... Card detect pin, from PBL_GPIO(), or PBL_GPIO_NONE.
 */
#define PBL_MMC_PL18X_DEFINE(sym, _name, _base, _irq, _clk, _rst, _pinctrl, _periphid, _max_hz, \
                             _bus_width, _flags, _cd_debounce_ms, ...)                          \
  PBL_MMC_HOST_STATE_DEFINE(sym);                                                               \
  static struct pbl_mmc_pl18x_state sym##_pl18x_state = {                                       \
    .done = PBL_SEM_INITIALIZER(0, 1),                                                          \
  };                                                                                            \
  PBL_DEVICE_INSTANCE(sym, struct pbl_mmc_pl18x, struct pbl_mmc_host, host) = {                 \
    .host = PBL_MMC_HOST_INIT(sym, _name, nullptr, &pbl_mmc_pl18x_ops, _max_hz, _bus_width,     \
                              PBL_MMC_PL18X__MAX_BLOCKS, _flags, _cd_debounce_ms, __VA_ARGS__), \
    .state = &sym##_pl18x_state,                                                                \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                               \
    .clk = _clk,                                                                                \
    .rst = _rst,                                                                                \
    .base = (_base),                                                                            \
    .irq = (_irq),                                                                              \
    .periphid = (_periphid),                                                                    \
  };                                                                                            \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_MMC_PL18X_IRQ_PRIO, pbl_mmc_pl18x_irq_handler, &sym##_inst, 0)

/** @} */
