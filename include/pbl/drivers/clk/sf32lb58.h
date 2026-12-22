/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk/driver.h>

/**
 * @defgroup drivers_clk_sf32lb58 SF32LB58 clocks
 * @ingroup drivers_clk
 * @brief @ref drivers_clk controllers of the SF32LB58: the HPSYS RCC and the PMUC oscillators.
 *
 * The HPSYS RCC derives the system and peripheral clocks from the HRC48 and HXT48 oscillators.
 * Gate numbers are (register index << 5) | bit, register 0 being ENR1, and a gate runs at the
 * rate of the clock it gates; the clocks before the gates follow.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clk_controller pbl_clk_sf32lb58_hpsys_rcc;
extern const struct pbl_clk_controller pbl_clk_sf32lb58_pmuc;
/** @endcond */

/** HPSYS RCC clock controller. */
#define SF32LB58_HPSYS_RCC (&pbl_clk_sf32lb58_hpsys_rcc)

/** @name HPSYS RCC gates
 * @{
 */
#define SF32LB58_HPSYS_CLK_DMAC1    0
#define SF32LB58_HPSYS_CLK_MAILBOX1 1
#define SF32LB58_HPSYS_CLK_PINMUX1  2
#define SF32LB58_HPSYS_CLK_USART1   3
#define SF32LB58_HPSYS_CLK_USART2   4
#define SF32LB58_HPSYS_CLK_EZIP1    5
#define SF32LB58_HPSYS_CLK_EPIC     6
#define SF32LB58_HPSYS_CLK_LCDC1    7
#define SF32LB58_HPSYS_CLK_I2S1     8
#define SF32LB58_HPSYS_CLK_I2S2     9
#define SF32LB58_HPSYS_CLK_SYSCFG1  10
#define SF32LB58_HPSYS_CLK_EFUSEC   11
#define SF32LB58_HPSYS_CLK_AES      12
#define SF32LB58_HPSYS_CLK_CRC1     13
#define SF32LB58_HPSYS_CLK_TRNG     14
#define SF32LB58_HPSYS_CLK_GPTIM1   15
#define SF32LB58_HPSYS_CLK_GPTIM2   16
#define SF32LB58_HPSYS_CLK_BTIM1    17
#define SF32LB58_HPSYS_CLK_BTIM2    18
#define SF32LB58_HPSYS_CLK_SPI1     20
#define SF32LB58_HPSYS_CLK_SPI2     21
#define SF32LB58_HPSYS_CLK_EXTDMA   22
#define SF32LB58_HPSYS_CLK_DMAC2    23
#define SF32LB58_HPSYS_CLK_I2C1     27
#define SF32LB58_HPSYS_CLK_I2C2     28
#define SF32LB58_HPSYS_CLK_GPIO1    32
#define SF32LB58_HPSYS_CLK_MPI1     33
#define SF32LB58_HPSYS_CLK_MPI2     34
#define SF32LB58_HPSYS_CLK_MPI3     35
#define SF32LB58_HPSYS_CLK_SDMMC1   36
#define SF32LB58_HPSYS_CLK_SDMMC2   37
#define SF32LB58_HPSYS_CLK_USBC     38
#define SF32LB58_HPSYS_CLK_I2C3     40
#define SF32LB58_HPSYS_CLK_ATIM1    41
#define SF32LB58_HPSYS_CLK_ATIM2    42
#define SF32LB58_HPSYS_CLK_MPI4     43
#define SF32LB58_HPSYS_CLK_USART3   44
#define SF32LB58_HPSYS_CLK_CAN1     49
#define SF32LB58_HPSYS_CLK_CAN2     50
#define SF32LB58_HPSYS_CLK_AUDCODEC 51
#define SF32LB58_HPSYS_CLK_AUDPRC   52
#define SF32LB58_HPSYS_CLK_I2C4     57
/** @} */

/** @name HPSYS RCC clocks before the gates
 * @{
 */
/** clk_hpsys: HRC48, HXT48 or DLL1. */
#define SF32LB58_HPSYS_CLK_SYS 64
/** hclk_hpsys, clk_hpsys divided: AHB, CPU and memories. */
#define SF32LB58_HPSYS_CLK_HCLK 65
/** pclk_hpsys, hclk_hpsys divided: APB. */
#define SF32LB58_HPSYS_CLK_PCLK 66
/** pclk2_hpsys, hclk_hpsys divided: HPSYS AON registers. */
#define SF32LB58_HPSYS_CLK_PCLK2 67
/** DLL1, from HXT48. */
#define SF32LB58_HPSYS_CLK_DLL1 68
/** clk_peri_hpsys: HRC48 or HXT48, for USART, SPI, I2C and CAN. */
#define SF32LB58_HPSYS_CLK_PERI 69
/** DLL2, from HXT48. */
#define SF32LB58_HPSYS_CLK_DLL2 70
/** DLL3, from HXT48. */
#define SF32LB58_HPSYS_CLK_DLL3 71
/** MPI1 to MPI4 kernel clocks: clk_hpsys or a DLL. */
#define SF32LB58_HPSYS_CLK_MPI1_K 72
#define SF32LB58_HPSYS_CLK_MPI2_K 73
#define SF32LB58_HPSYS_CLK_MPI3_K 74
#define SF32LB58_HPSYS_CLK_MPI4_K 75
/** SDMMC1 and SDMMC2 kernel clock: clk_hpsys or a DLL. */
#define SF32LB58_HPSYS_CLK_SDMMC_K 76
/** USB controller kernel clock: clk_hpsys, divided. */
#define SF32LB58_HPSYS_CLK_USBC_K 77
/** @} */

/** @cond INTERNAL_HIDDEN */
#define SF32LB58_HPSYS_NUM_CLKS 78
/** @endcond */

/** PMUC clock controller, the oscillators and clk_lp. */
#define SF32LB58_PMUC (&pbl_clk_sf32lb58_pmuc)

/**
 * @name PMUC clocks
 *
 * LRC10 has its nominal rate. LXT32 starts when first used and runs from then on, HXT48_DLL gates
 * the DLL buffer, and the other oscillators always run.
 * @{
 */
#define SF32LB58_CLK_LRC10 0
#define SF32LB58_CLK_LXT32 1
#define SF32LB58_CLK_HRC48 2
#define SF32LB58_CLK_HXT48 3
/** HXT48 as the DLLs take it, through a buffer of its own. */
#define SF32LB58_CLK_HXT48_DLL 4
/** clk_lp: LRC10 or LXT32, for the RTC, the low-power timers and the watchdogs. */
#define SF32LB58_CLK_LP 5
/** @} */

/** @cond INTERNAL_HIDDEN */
#define SF32LB58_PMUC_NUM_CLKS 6

struct pbl_clk_sf32lb58_hpsys_rcc {
  struct pbl_clk_controller ctrl;
  uintptr_t base;
  uintptr_t cfg;
  struct pbl_clk hrc48;
  struct pbl_clk hxt48;
  struct pbl_clk hxt48_dll;
  const struct pbl_clk_assigned *assigned;
};

struct pbl_clk_sf32lb58_pmuc {
  struct pbl_clk_controller ctrl;
  uintptr_t base;
  struct pbl_clk hxt48;
  struct pbl_clk lxt32;
  const struct pbl_clk_assigned *assigned;
};

extern const struct pbl_clk_controller_ops pbl_clk_sf32lb58_hpsys_rcc_ops;
int pbl_clk_sf32lb58_hpsys_rcc_init(const struct pbl_device *dev);
extern const struct pbl_clk_controller_ops pbl_clk_sf32lb58_pmuc_ops;
int pbl_clk_sf32lb58_pmuc_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the SF32LB58 HPSYS RCC clock controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base RCC registers.
 * @param _cfg HPSYS_CFG registers.
 * @param _hrc48 HRC48 oscillator, from PBL_CLK().
 * @param _hxt48 HXT48 crystal, from PBL_CLK().
 * @param _hxt48_dll HXT48 through the DLL buffer, from PBL_CLK().
 * @param ... Assigned clocks, from PBL_CLK_ASSIGNED().
 */
#define PBL_CLK_SF32LB58_HPSYS_RCC_DEFINE(sym, _name, _base, _cfg, _hrc48, _hxt48, _hxt48_dll,     \
                                          ...)                                                     \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, SF32LB58_HPSYS_NUM_CLKS);                                   \
  PBL_CLK_ASSIGNED_DEFINE(sym##_assigned, __VA_ARGS__);                                            \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_sf32lb58_hpsys_rcc, struct pbl_clk_controller, ctrl) = { \
    .ctrl = PBL_CLK_CONTROLLER_INIT(sym, _name, pbl_clk_sf32lb58_hpsys_rcc_init, nullptr,          \
                                    &pbl_clk_sf32lb58_hpsys_rcc_ops),                              \
    .base = (_base),                                                                               \
    .cfg = (_cfg),                                                                                 \
    .hrc48 = _hrc48,                                                                               \
    .hxt48 = _hxt48,                                                                               \
    .hxt48_dll = _hxt48_dll,                                                                       \
    .assigned = sym##_assigned,                                                                    \
  }

/**
 * @brief Define the SF32LB58 PMUC clock controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base PMUC registers.
 * @param _hxt48 HXT48 crystal, from PBL_CLK().
 * @param _lxt32 LXT32 crystal, from PBL_CLK(), or {} without one.
 * @param ... Assigned clocks, from PBL_CLK_ASSIGNED().
 */
#define PBL_CLK_SF32LB58_PMUC_DEFINE(sym, _name, _base, _hxt48, _lxt32, ...)                  \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, SF32LB58_PMUC_NUM_CLKS);                               \
  PBL_CLK_ASSIGNED_DEFINE(sym##_assigned, __VA_ARGS__);                                       \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_sf32lb58_pmuc, struct pbl_clk_controller, ctrl) = { \
    .ctrl = PBL_CLK_CONTROLLER_INIT(sym, _name, pbl_clk_sf32lb58_pmuc_init, nullptr,          \
                                    &pbl_clk_sf32lb58_pmuc_ops),                              \
    .base = (_base),                                                                          \
    .hxt48 = _hxt48,                                                                          \
    .lxt32 = _lxt32,                                                                          \
    .assigned = sym##_assigned,                                                               \
  }

/** @} */
