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
 * @defgroup drivers_mmc_sdhci SDHCI
 * @ingroup drivers_mmc
 * @brief @ref drivers_mmc host driver for controllers with the SD Host Controller Interface.
 *
 * The controller is of version 3.00 of the interface or later. It clocks the card from its base
 * clock divided by 2 or more, and moves the blocks with its own DMA, at most
 * @ref PBL_MMC_SDHCI_MAX_BLOCKS per command.
 *
 * @code{.c}
 * PBL_MMC_SDHCI_DEFINE(s_sdmmc2, "sdmmc2", 0x40086000, 80, PBL_MMC_SDHCI_SF32LB58,
 *                      PBL_CLK(&s_hpsys_rcc, SF32LB58_HPSYS_RCC_CLK_SDMMC2),
 *                      PBL_RESET(&s_hpsys_rcc_reset, SF32LB58_HPSYS_RCC_RST_SDMMC2),
 *                      s_sdmmc2_pins, 50000000, 4, PBL_MMC_CAP_SD_HIGHSPEED, 200,
 *                      PBL_GPIO(&s_gpio2, 58, PBL_GPIO_ACTIVE_LOW));
 * @endcode
 * @{
 */

/** @brief Most blocks one command moves. */
#define PBL_MMC_SDHCI_MAX_BLOCKS 1024U

/** @brief Controllers, by how they depart from the interface. */
enum pbl_mmc_sdhci_variant {
  /** As the interface describes. */
  PBL_MMC_SDHCI_STANDARD,
  /** SiFli SF32LB58. */
  PBL_MMC_SDHCI_SF32LB58,
};

/** @cond INTERNAL_HIDDEN */
struct pbl_mmc_sdhci_state {
  struct pbl_sem done;
  const struct pbl_mmc_data *data;
  struct pbl_mmc_ios ios;
  uint32_t dma_addr;
  uint32_t status;
};
/** @endcond */

/** @brief SDHCI host. */
struct pbl_mmc_sdhci {
  /** MMC host. */
  struct pbl_mmc_host host;
  /** Driver runtime state. */
  struct pbl_mmc_sdhci_state *state;
  /** CLK, CMD and DAT pins. */
  struct pbl_pinctrl pinctrl;
  /** Base clock. */
  struct pbl_clk clk;
  /** Controller reset. */
  struct pbl_reset rst;
  /** Registers. */
  uintptr_t base;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** Controller. */
  enum pbl_mmc_sdhci_variant variant;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_mmc_host_ops pbl_mmc_sdhci_ops;
void pbl_mmc_sdhci_irq_handler(const struct pbl_mmc_sdhci *sdhci);
/** @endcond */

/**
 * @brief Define an SDHCI host.
 *
 * @param sym Symbol of the host.
 * @param _name Name.
 * @param _base Register base address.
 * @param _irq Interrupt line.
 * @param _variant Controller, an enum pbl_mmc_sdhci_variant.
 * @param _clk Base clock, from PBL_CLK().
 * @param _rst Controller reset, from PBL_RESET().
 * @param _pinctrl Pin states.
 * @param _max_hz Highest card clock, in Hz.
 * @param _bus_width Data lines wired to the card: 1, 4 or 8.
 * @param _flags @c PBL_MMC_CAP_* flags.
 * @param _cd_debounce_ms Time the card detect pin stays unchanged before its listeners hear of
 *                        it, in ms.
 * @param ... Card detect pin, from PBL_GPIO(), or PBL_GPIO_NONE.
 */
#define PBL_MMC_SDHCI_DEFINE(sym, _name, _base, _irq, _variant, _clk, _rst, _pinctrl, _max_hz, \
                             _bus_width, _flags, _cd_debounce_ms, ...)                         \
  PBL_MMC_HOST_STATE_DEFINE(sym);                                                              \
  static struct pbl_mmc_sdhci_state sym##_sdhci_state = {                                      \
    .done = PBL_SEM_INITIALIZER(0, 1),                                                         \
  };                                                                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_mmc_sdhci, struct pbl_mmc_host, host) = {                \
    .host = PBL_MMC_HOST_INIT(sym, _name, nullptr, &pbl_mmc_sdhci_ops, _max_hz, _bus_width,    \
                              PBL_MMC_SDHCI_MAX_BLOCKS, _flags, _cd_debounce_ms, __VA_ARGS__), \
    .state = &sym##_sdhci_state,                                                               \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                              \
    .clk = _clk,                                                                               \
    .rst = _rst,                                                                               \
    .base = (_base),                                                                           \
    .irq = (_irq),                                                                             \
    .variant = (_variant),                                                                     \
  };                                                                                           \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_MMC_SDHCI_IRQ_PRIO, pbl_mmc_sdhci_irq_handler, &sym##_inst, 0)

/** @} */
