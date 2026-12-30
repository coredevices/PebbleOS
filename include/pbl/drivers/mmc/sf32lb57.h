/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/dma.h>
#include <pbl/drivers/mmc/driver.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/reset.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/sem.h>

/**
 * @defgroup drivers_mmc_sf32lb57 SiFli SF32LB57 SDMMC
 * @ingroup drivers_mmc
 * @brief @ref drivers_mmc driver for the SDMMC controllers of the SiFli SF32LB57.
 *
 * The controller sends commands and runs the data path; blocks move between memory and its FIFO
 * through a DMA channel, which serves both directions. It clocks the card from its own clock
 * divided by 2 or more, and moves at most @ref MMC_SF32LB57_MAX_BLOCKS blocks of 512 bytes per
 * command.
 *
 * @code{.c}
 * PBL_MMC_SF32LB57_DEFINE(s_sdmmc2, "sdmmc2", 0x50046000, 81,
 *                         PBL_CLK(&s_hpsys_rcc, SF32LB57_HPSYS_RCC_CLK_SDMMC2),
 *                         PBL_RESET(&s_hpsys_rcc_reset, SF32LB57_HPSYS_RCC_RST_SDMMC2),
 *                         s_sdmmc2_pins, &s_sdmmc2_dma, 48000000, 4, PBL_MMC_CAP_SD_HIGHSPEED,
 *                         200, PBL_GPIO(&s_gpioa, 11, PBL_GPIO_ACTIVE_LOW));
 * @endcode
 * @{
 */

/** @brief Most 512-byte blocks one command moves. */
#define MMC_SF32LB57_MAX_BLOCKS 127U

/** @cond INTERNAL_HIDDEN */
struct pbl_mmc_sf32lb57_state {
  struct pbl_sem done;
  struct pbl_sem dma_done;
  const struct pbl_mmc_data *data;
  uint32_t status;
  int dma_status;
  uint32_t clock_hz;
  uint8_t bus_width;
  bool sdio_irq;
};
/** @endcond */

/** @brief SiFli SF32LB57 SDMMC controller. */
struct pbl_mmc_sf32lb57 {
  /** MMC host. */
  struct pbl_mmc_host host;
  /** Driver runtime state. */
  struct pbl_mmc_sf32lb57_state *state;
  /** CLK, CMD and DAT pins. */
  struct pbl_pinctrl pinctrl;
  /** Controller clock. */
  struct pbl_clk clk;
  /** Controller reset. */
  struct pbl_reset rst;
  /** DMA channel, for both directions. */
  const struct pbl_dma_chan *dma;
  /** Registers. */
  uintptr_t base;
  /** Interrupt line. */
  pbl_irq_t irq;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_mmc_host_ops pbl_mmc_sf32lb57_ops;
void pbl_mmc_sf32lb57_irq_handler(const struct pbl_mmc_sf32lb57 *sdmmc);
/** @endcond */

/**
 * @brief Define a SiFli SF32LB57 SDMMC controller.
 *
 * @param sym Symbol of the host.
 * @param _name Name.
 * @param _base Register base address.
 * @param _irq Interrupt line.
 * @param _clk Controller clock, from PBL_CLK().
 * @param _rst Controller reset, from PBL_RESET().
 * @param _pinctrl Pin states.
 * @param _dma DMA channel.
 * @param _max_hz Highest card clock, in Hz.
 * @param _bus_width Data lines wired to the card: 1 or 4.
 * @param _flags @c PBL_MMC_CAP_* flags.
 * @param _cd_debounce_ms Time the card detect pin stays unchanged before its listeners hear of
 *                        it, in ms.
 * @param ... Card detect pin, from PBL_GPIO(), or PBL_GPIO_NONE.
 */
#define PBL_MMC_SF32LB57_DEFINE(sym, _name, _base, _irq, _clk, _rst, _pinctrl, _dma, _max_hz,  \
                                _bus_width, _flags, _cd_debounce_ms, ...)                      \
  PBL_MMC_HOST_STATE_DEFINE(sym);                                                              \
  static struct pbl_mmc_sf32lb57_state sym##_sf32lb57_state = {                                \
    .done = PBL_SEM_INITIALIZER(0, 1),                                                         \
    .dma_done = PBL_SEM_INITIALIZER(0, 1),                                                     \
  };                                                                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_mmc_sf32lb57, struct pbl_mmc_host, host) = {             \
    .host = PBL_MMC_HOST_INIT(sym, _name, nullptr, &pbl_mmc_sf32lb57_ops, _max_hz, _bus_width, \
                              MMC_SF32LB57_MAX_BLOCKS, _flags, _cd_debounce_ms, __VA_ARGS__),  \
    .state = &sym##_sf32lb57_state,                                                            \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                              \
    .clk = _clk,                                                                               \
    .rst = _rst,                                                                               \
    .dma = (_dma),                                                                             \
    .base = (_base),                                                                           \
    .irq = (_irq),                                                                             \
  };                                                                                           \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_MMC_SF32LB57_IRQ_PRIO, pbl_mmc_sf32lb57_irq_handler,        \
                      &sym##_inst, 0)

/** @} */
