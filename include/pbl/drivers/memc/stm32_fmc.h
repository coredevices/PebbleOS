/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/memc/driver.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/util/size.h>

/**
 * @defgroup drivers_memc_stm32_fmc STM32 FMC
 * @ingroup drivers
 * @brief Core of the STM32 flexible memory controller.
 *
 * The controller drives NOR flash, SRAM and PSRAM on the four chip selects of its first bank, each
 * a 64 MiB window from 0x60000000, and SDRAM on its SDRAM banks. The core owns the registers, the
 * clock and the pins. It sets up the chip selects of the first bank from the devicetree when it
 * comes up, before the drivers of the memories on them, which see a memory window. SDRAM has a
 * driver of its own, which prepares the controller through the core.
 * @{
 */

/** @brief Asynchronous mode 1 SRAM chip select. */
#define PBL_MEMC_STM32_FMC_CS_SRAM 0U
/** @brief Asynchronous mode 1 PSRAM chip select. */
#define PBL_MEMC_STM32_FMC_CS_PSRAM 1U
/** @brief Asynchronous mode 2 NOR chip select. */
#define PBL_MEMC_STM32_FMC_CS_NOR 4U

/** @brief A chip select of the first bank, with timings in nanoseconds. */
struct pbl_memc_stm32_fmc_cs {
  /** CPU address of its window. */
  uintptr_t addr;
  /** Transaction type, @c PBL_MEMC_STM32_FMC_CS_*. */
  uint8_t type;
  /** Whether address and data share the data bus. */
  bool mux;
  /** Data bus width, in bits. */
  uint8_t width;
  /** Address setup. */
  uint16_t addr_setup_ns;
  /** Address hold, on a multiplexed bus. */
  uint16_t addr_hold_ns;
  /** Data phase. */
  uint16_t data_setup_ns;
  /** Bus turnaround between transactions. */
  uint16_t bus_turnaround_ns;
};

/**
 * @brief Initializer for a struct pbl_memc_stm32_fmc_cs.
 *
 * @param _addr CPU address of the window.
 * @param _type Transaction type, @c PBL_MEMC_STM32_FMC_CS_*.
 * @param _mux Whether address and data share the data bus.
 * @param _width Data bus width, in bits.
 * @param _addr_setup_ns Address setup, in nanoseconds.
 * @param _addr_hold_ns Address hold, in nanoseconds.
 * @param _data_setup_ns Data phase, in nanoseconds.
 * @param _bus_turnaround_ns Bus turnaround, in nanoseconds.
 */
#define PBL_MEMC_STM32_FMC_CS(_addr, _type, _mux, _width, _addr_setup_ns, _addr_hold_ns, \
                              _data_setup_ns, _bus_turnaround_ns)                        \
  {                                                                                      \
    .addr = (_addr),                                                                     \
    .type = (_type),                                                                     \
    .mux = (_mux),                                                                       \
    .width = (_width),                                                                   \
    .addr_setup_ns = (_addr_setup_ns),                                                   \
    .addr_hold_ns = (_addr_hold_ns),                                                     \
    .data_setup_ns = (_data_setup_ns),                                                   \
    .bus_turnaround_ns = (_bus_turnaround_ns),                                           \
  }

/** @cond INTERNAL_HIDDEN */
struct pbl_memc_stm32_fmc_state {
  bool prepared;
};

int pbl_memc_stm32_fmc_init(const struct pbl_device *dev);
/** @endcond */

/** @brief STM32 FMC. */
struct pbl_memc_stm32_fmc {
  /** Device. */
  struct pbl_device dev;
  /** Registers. */
  uintptr_t base;
  /** Clock. */
  struct pbl_clk clk;
  /** Pins. */
  struct pbl_pinctrl pinctrl;
  /** Whether the controller has the global enable of the STM32H7. */
  bool fmcen;
  /** Chip selects of the first bank to set up. */
  const struct pbl_memc_stm32_fmc_cs *cs;
  /** Number of chip selects to set up. */
  uint8_t num_cs;
  /** Runtime state. */
  struct pbl_memc_stm32_fmc_state *state;
};

/**
 * @brief Define an STM32 FMC.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers.
 * @param _clk Clock, from PBL_CLK().
 * @param _pinctrl Default state of its pins.
 * @param _fmcen Whether the controller has the global enable of the STM32H7.
 * @param ... PBL_MEMC_STM32_FMC_CS() initializers of the chip selects to set up.
 */
#define PBL_MEMC_STM32_FMC_DEFINE(sym, _name, _base, _clk, _pinctrl, _fmcen, ...)                \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                  \
  static struct pbl_memc_stm32_fmc_state sym##_fmc_state;                                        \
  static const struct pbl_memc_stm32_fmc_cs sym##_cs[] = {__VA_ARGS__};                          \
  const struct pbl_memc_stm32_fmc sym = {                                                        \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_memc_stm32_fmc_init, nullptr, &pbl_memc_class), \
    .base = (_base),                                                                             \
    .clk = _clk,                                                                                 \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                                \
    .fmcen = (_fmcen),                                                                           \
    .cs = sym##_cs,                                                                              \
    .num_cs = PBL_ARRAY_SIZE(sym##_cs),                                                          \
    .state = &sym##_fmc_state,                                                                   \
  };                                                                                             \
  PBL_DEVICE_REGISTER(sym, &sym.dev)

/**
 * @brief Enable the clock and select the pins of a controller, once, and get its clock rate.
 *
 * @param fmc Controller.
 * @param[out] hz Clock rate, in Hz.
 * @return 0 or a negative errno.
 */
int pbl_memc_stm32_fmc_prepare(const struct pbl_memc_stm32_fmc *fmc, uint32_t *hz);

/** @} */
