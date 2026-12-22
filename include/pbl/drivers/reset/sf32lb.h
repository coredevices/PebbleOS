/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/reset/driver.h>

/**
 * @defgroup drivers_reset_sf32lb SF32LB RCC resets
 * @ingroup drivers_reset
 * @brief @ref drivers_reset controller of the SF32LB52 HPSYS RCC.
 *
 * Reset numbers are (register index << 5) | bit, register 0 being RSTR1.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_reset_controller pbl_reset_sf32lb_hpsys_rcc;
/** @endcond */

/** HPSYS RCC reset controller. */
#define SF32LB_HPSYS_RCC_RESET (&pbl_reset_sf32lb_hpsys_rcc)

/** @name HPSYS RCC reset lines
 * @{
 */
#define SF32LB52_HPSYS_RST_DMAC1    0
#define SF32LB52_HPSYS_RST_MAILBOX1 1
#define SF32LB52_HPSYS_RST_PINMUX1  2
#define SF32LB52_HPSYS_RST_USART1   3
#define SF32LB52_HPSYS_RST_USART2   4
#define SF32LB52_HPSYS_RST_EZIP1    5
#define SF32LB52_HPSYS_RST_EPIC     6
#define SF32LB52_HPSYS_RST_LCDC1    7
#define SF32LB52_HPSYS_RST_I2S1     8
#define SF32LB52_HPSYS_RST_SYSCFG1  10
#define SF32LB52_HPSYS_RST_EFUSEC   11
#define SF32LB52_HPSYS_RST_AES      12
#define SF32LB52_HPSYS_RST_CRC1     13
#define SF32LB52_HPSYS_RST_TRNG     14
#define SF32LB52_HPSYS_RST_GPTIM1   15
#define SF32LB52_HPSYS_RST_GPTIM2   16
#define SF32LB52_HPSYS_RST_BTIM1    17
#define SF32LB52_HPSYS_RST_BTIM2    18
#define SF32LB52_HPSYS_RST_SPI1     20
#define SF32LB52_HPSYS_RST_SPI2     21
#define SF32LB52_HPSYS_RST_EXTDMA   22
#define SF32LB52_HPSYS_RST_PDM1     25
#define SF32LB52_HPSYS_RST_I2C1     27
#define SF32LB52_HPSYS_RST_I2C2     28
#define SF32LB52_HPSYS_RST_PTC1     31
#define SF32LB52_HPSYS_RST_GPIO1    32
#define SF32LB52_HPSYS_RST_MPI1     33
#define SF32LB52_HPSYS_RST_MPI2     34
#define SF32LB52_HPSYS_RST_SDMMC1   36
#define SF32LB52_HPSYS_RST_USBC     38
#define SF32LB52_HPSYS_RST_I2C3     40
#define SF32LB52_HPSYS_RST_ATIM1    41
#define SF32LB52_HPSYS_RST_USART3   44
#define SF32LB52_HPSYS_RST_AUDCODEC 51
#define SF32LB52_HPSYS_RST_AUDPRC   52
#define SF32LB52_HPSYS_RST_GPADC    54
#define SF32LB52_HPSYS_RST_TSEN     55
#define SF32LB52_HPSYS_RST_I2C4     57
/** @} */

/** @name SF32LB57 HPSYS RCC reset lines
 * @{
 */
#define SF32LB57_HPSYS_RST_DMAC1    0
#define SF32LB57_HPSYS_RST_MAILBOX1 1
#define SF32LB57_HPSYS_RST_PINMUX1  2
#define SF32LB57_HPSYS_RST_USART1   3
#define SF32LB57_HPSYS_RST_USART2   4
#define SF32LB57_HPSYS_RST_EZIP1    5
#define SF32LB57_HPSYS_RST_EPIC     6
#define SF32LB57_HPSYS_RST_LCDC1    7
#define SF32LB57_HPSYS_RST_I2S1     8
#define SF32LB57_HPSYS_RST_I2S2     9
#define SF32LB57_HPSYS_RST_SYSCFG1  10
#define SF32LB57_HPSYS_RST_EFUSEC   11
#define SF32LB57_HPSYS_RST_AES      12
#define SF32LB57_HPSYS_RST_CRC1     13
#define SF32LB57_HPSYS_RST_TRNG     14
#define SF32LB57_HPSYS_RST_GPTIM1   15
#define SF32LB57_HPSYS_RST_GPTIM2   16
#define SF32LB57_HPSYS_RST_BTIM1    17
#define SF32LB57_HPSYS_RST_BTIM2    18
#define SF32LB57_HPSYS_RST_PWM1     19
#define SF32LB57_HPSYS_RST_SPI1     20
#define SF32LB57_HPSYS_RST_SPI2     21
#define SF32LB57_HPSYS_RST_PDM1     25
#define SF32LB57_HPSYS_RST_PDM2     26
#define SF32LB57_HPSYS_RST_I2C1     27
#define SF32LB57_HPSYS_RST_I2C2     28
#define SF32LB57_HPSYS_RST_PTM1     31
#define SF32LB57_HPSYS_RST_GPIO1    32
#define SF32LB57_HPSYS_RST_MPI1     33
#define SF32LB57_HPSYS_RST_MPI2     34
#define SF32LB57_HPSYS_RST_MPI3     35
#define SF32LB57_HPSYS_RST_SDMMC1   36
#define SF32LB57_HPSYS_RST_SDMMC2   37
#define SF32LB57_HPSYS_RST_USBC     38
#define SF32LB57_HPSYS_RST_I2C3     40
#define SF32LB57_HPSYS_RST_ATIM1    41
#define SF32LB57_HPSYS_RST_ATIM2    42
#define SF32LB57_HPSYS_RST_USART3   44
#define SF32LB57_HPSYS_RST_DCMI     45
#define SF32LB57_HPSYS_RST_CAN1     49
#define SF32LB57_HPSYS_RST_CAN2     50
#define SF32LB57_HPSYS_RST_AUDCODEC 51
#define SF32LB57_HPSYS_RST_AUDPRC   52
#define SF32LB57_HPSYS_RST_GPADC    54
#define SF32LB57_HPSYS_RST_TSEN     55
#define SF32LB57_HPSYS_RST_JPEGD    56
#define SF32LB57_HPSYS_RST_I2C4     57
/** @} */

/** @name SF32LB58 HPSYS RCC reset lines
 * @{
 */
#define SF32LB58_HPSYS_RST_DMAC1    0
#define SF32LB58_HPSYS_RST_MAILBOX1 1
#define SF32LB58_HPSYS_RST_PINMUX1  2
#define SF32LB58_HPSYS_RST_USART1   3
#define SF32LB58_HPSYS_RST_USART2   4
#define SF32LB58_HPSYS_RST_EZIP1    5
#define SF32LB58_HPSYS_RST_EPIC     6
#define SF32LB58_HPSYS_RST_LCDC1    7
#define SF32LB58_HPSYS_RST_I2S1     8
#define SF32LB58_HPSYS_RST_I2S2     9
#define SF32LB58_HPSYS_RST_SYSCFG1  10
#define SF32LB58_HPSYS_RST_EFUSEC   11
#define SF32LB58_HPSYS_RST_AES      12
#define SF32LB58_HPSYS_RST_CRC1     13
#define SF32LB58_HPSYS_RST_TRNG     14
#define SF32LB58_HPSYS_RST_GPTIM1   15
#define SF32LB58_HPSYS_RST_GPTIM2   16
#define SF32LB58_HPSYS_RST_BTIM1    17
#define SF32LB58_HPSYS_RST_BTIM2    18
#define SF32LB58_HPSYS_RST_SPI1     20
#define SF32LB58_HPSYS_RST_SPI2     21
#define SF32LB58_HPSYS_RST_EXTDMA   22
#define SF32LB58_HPSYS_RST_DMAC2    23
#define SF32LB58_HPSYS_RST_NNACC1   24
#define SF32LB58_HPSYS_RST_PDM1     25
#define SF32LB58_HPSYS_RST_PDM2     26
#define SF32LB58_HPSYS_RST_I2C1     27
#define SF32LB58_HPSYS_RST_I2C2     28
#define SF32LB58_HPSYS_RST_DSIHOST  29
#define SF32LB58_HPSYS_RST_DSIPHY   30
#define SF32LB58_HPSYS_RST_PTC1     31
#define SF32LB58_HPSYS_RST_GPIO1    32
#define SF32LB58_HPSYS_RST_MPI1     33
#define SF32LB58_HPSYS_RST_MPI2     34
#define SF32LB58_HPSYS_RST_MPI3     35
#define SF32LB58_HPSYS_RST_SDMMC1   36
#define SF32LB58_HPSYS_RST_SDMMC2   37
#define SF32LB58_HPSYS_RST_USBC     38
#define SF32LB58_HPSYS_RST_I2C3     40
#define SF32LB58_HPSYS_RST_ATIM1    41
#define SF32LB58_HPSYS_RST_ATIM2    42
#define SF32LB58_HPSYS_RST_MPI4     43
#define SF32LB58_HPSYS_RST_USART3   44
#define SF32LB58_HPSYS_RST_EZIP2    45
#define SF32LB58_HPSYS_RST_FFT1     46
#define SF32LB58_HPSYS_RST_FACC1    47
#define SF32LB58_HPSYS_RST_CAN1     49
#define SF32LB58_HPSYS_RST_CAN2     50
#define SF32LB58_HPSYS_RST_AUDCODEC 51
#define SF32LB58_HPSYS_RST_AUDPRC   52
#define SF32LB58_HPSYS_RST_GPU      53
#define SF32LB58_HPSYS_RST_JENC     54
#define SF32LB58_HPSYS_RST_JDEC     55
#define SF32LB58_HPSYS_RST_I2C4     57
/** @} */

/** @brief HPSYS RCC reset controller. */
struct pbl_reset_sf32lb {
  /** Reset controller. */
  struct pbl_reset_controller ctrl;
  /** Registers. */
  uintptr_t base;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_reset_controller_ops pbl_reset_sf32lb_ops;
/** @endcond */

/** Number of reset lines of the HPSYS RCC. */
#define PBL_RESET_SF32LB_NUM_LINES 64U

/**
 * @brief Define the reset controller of an HPSYS RCC.
 *
 * @param sym Symbol of the controller.
 * @param _name Name of the RCC; the controller is named after it.
 * @param _base RCC registers.
 */
#define PBL_RESET_SF32LB_DEFINE(sym, _name, _base)                                         \
  PBL_RESET_CONTROLLER_STATE_DEFINE(sym);                                                  \
  PBL_DEVICE_INSTANCE(sym, struct pbl_reset_sf32lb, struct pbl_reset_controller, ctrl) = { \
    .ctrl = PBL_RESET_CONTROLLER_INIT(sym, _name "_reset", nullptr, nullptr,               \
                                      &pbl_reset_sf32lb_ops, PBL_RESET_SF32LB_NUM_LINES),  \
    .base = (_base),                                                                       \
  }

/** @} */
