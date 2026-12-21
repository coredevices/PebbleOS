/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk/driver.h>

/**
 * @defgroup drivers_clk_stm32l4 STM32L4 RCC
 * @ingroup drivers_clk
 * @brief @ref drivers_clk controller of the ST STM32L4 RCC.
 *
 * The oscillators, the PLL, the system clock and the bus clocks are clocks of the controller,
 * parents of the gated peripheral clocks. A peripheral with a kernel clock selection, a U(S)ART,
 * an I2C or an LPTIM, takes the input it selects as its parent, and a timer runs at twice its APB
 * clock when that one is divided. The other peripherals run on their bus clock.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clk_controller pbl_clk_stm32l4;
/** @endcond */

/** @brief Clock controller. */
#define STM32L4_RCC (&pbl_clk_stm32l4)

/**
 * @name Clock IDs
 * @{
 */
/** MSI oscillator, 4 MHz out of reset, which the LSE trims when it is its parent. */
#define STM32L4_CLK_MSI 0
/** HSI16 oscillator, 16 MHz. */
#define STM32L4_CLK_HSI16 1
/** HSE oscillator. */
#define STM32L4_CLK_HSE 2
/** LSI oscillator, 32 kHz. */
#define STM32L4_CLK_LSI 3
/** LSE oscillator. */
#define STM32L4_CLK_LSE 4
/** HSI48 oscillator, 48 MHz. */
#define STM32L4_CLK_HSI48 5
/** PLL source: MSI, HSI16 or HSE. */
#define STM32L4_CLK_PLLSRC 6
/** PLL P output. */
#define STM32L4_CLK_PLL_P 7
/** PLL Q output. */
#define STM32L4_CLK_PLL_Q 8
/** PLL R output. */
#define STM32L4_CLK_PLL_R 9
/** System clock, SYSCLK: MSI, HSI16, HSE or PLL R. */
#define STM32L4_CLK_SYS 10
/** AHB clock, HCLK, which also runs the CPU. */
#define STM32L4_CLK_HCLK 11
/** APB1 clock, PCLK1. */
#define STM32L4_CLK_PCLK1 12
/** APB2 clock, PCLK2. */
#define STM32L4_CLK_PCLK2 13
/** RTC kernel clock, from the LSE, the LSI or the HSE divided by 32. */
#define STM32L4_CLK_RTC 14
/** Gated peripheral clocks. */
#define STM32L4_CLK_DMA1    15
#define STM32L4_CLK_DMA2    16
#define STM32L4_CLK_FLASH   17
#define STM32L4_CLK_CRC     18
#define STM32L4_CLK_TSC     19
#define STM32L4_CLK_DMA2D   20
#define STM32L4_CLK_GPIOA   21
#define STM32L4_CLK_GPIOB   22
#define STM32L4_CLK_GPIOC   23
#define STM32L4_CLK_GPIOD   24
#define STM32L4_CLK_GPIOE   25
#define STM32L4_CLK_GPIOF   26
#define STM32L4_CLK_GPIOG   27
#define STM32L4_CLK_GPIOH   28
#define STM32L4_CLK_GPIOI   29
#define STM32L4_CLK_OTGFS   30
#define STM32L4_CLK_ADC     31
#define STM32L4_CLK_DCMI    32
#define STM32L4_CLK_RNG     33
#define STM32L4_CLK_FMC     34
#define STM32L4_CLK_QSPI    35
#define STM32L4_CLK_TIM2    36
#define STM32L4_CLK_TIM3    37
#define STM32L4_CLK_TIM4    38
#define STM32L4_CLK_TIM5    39
#define STM32L4_CLK_TIM6    40
#define STM32L4_CLK_TIM7    41
#define STM32L4_CLK_LCD     42
#define STM32L4_CLK_RTCAPB  43
#define STM32L4_CLK_WWDG    44
#define STM32L4_CLK_SPI2    45
#define STM32L4_CLK_SPI3    46
#define STM32L4_CLK_USART2  47
#define STM32L4_CLK_USART3  48
#define STM32L4_CLK_UART4   49
#define STM32L4_CLK_UART5   50
#define STM32L4_CLK_I2C1    51
#define STM32L4_CLK_I2C2    52
#define STM32L4_CLK_I2C3    53
#define STM32L4_CLK_CRS     54
#define STM32L4_CLK_CAN1    55
#define STM32L4_CLK_CAN2    56
#define STM32L4_CLK_PWR     57
#define STM32L4_CLK_DAC1    58
#define STM32L4_CLK_OPAMP   59
#define STM32L4_CLK_LPTIM1  60
#define STM32L4_CLK_LPUART1 61
#define STM32L4_CLK_I2C4    62
#define STM32L4_CLK_SWPMI1  63
#define STM32L4_CLK_LPTIM2  64
#define STM32L4_CLK_SYSCFG  65
#define STM32L4_CLK_FW      66
#define STM32L4_CLK_SDMMC1  67
#define STM32L4_CLK_TIM1    68
#define STM32L4_CLK_SPI1    69
#define STM32L4_CLK_TIM8    70
#define STM32L4_CLK_USART1  71
#define STM32L4_CLK_TIM15   72
#define STM32L4_CLK_TIM16   73
#define STM32L4_CLK_TIM17   74
#define STM32L4_CLK_SAI1    75
#define STM32L4_CLK_SAI2    76
#define STM32L4_CLK_DFSDM1  77
/** @} */

/** @cond INTERNAL_HIDDEN */
#define PBL_CLK_STM32L4_NUM_CLKS 78
/** @endcond */

/** @brief STM32L4 RCC. */
struct pbl_clk_stm32l4 {
  /** Clock controller. */
  struct pbl_clk_controller ctrl;
  /** Registers. */
  uintptr_t base;
  /** PWR registers. */
  uintptr_t pwr;
  /** HSE input. */
  struct pbl_clk hse;
  /** LSE input. */
  struct pbl_clk lse;
  /** Assigned clocks, ending with an empty entry. */
  const struct pbl_clk_assigned *assigned;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clk_controller_ops pbl_clk_stm32l4_ops;
int pbl_clk_stm32l4_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the RCC.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers.
 * @param _pwr PWR registers.
 * @param _hse HSE input, from PBL_CLK().
 * @param _lse LSE input, from PBL_CLK().
 * @param ... Assigned clocks, PBL_CLK_ASSIGNED() initializers.
 */
#define PBL_CLK_STM32L4_DEFINE(sym, _name, _base, _pwr, _hse, _lse, ...)                          \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, PBL_CLK_STM32L4_NUM_CLKS);                                 \
  PBL_CLK_ASSIGNED_DEFINE(sym##_assigned, __VA_ARGS__);                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_stm32l4, struct pbl_clk_controller, ctrl) = {           \
    .ctrl =                                                                                       \
        PBL_CLK_CONTROLLER_INIT(sym, _name, pbl_clk_stm32l4_init, nullptr, &pbl_clk_stm32l4_ops), \
    .base = (_base),                                                                              \
    .pwr = (_pwr),                                                                                \
    .hse = _hse,                                                                                  \
    .lse = _lse,                                                                                  \
    .assigned = sym##_assigned,                                                                   \
  }

/** @} */
