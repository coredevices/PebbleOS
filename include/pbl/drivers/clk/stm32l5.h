/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk/driver.h>

/**
 * @defgroup drivers_clk_stm32l5 STM32L5 RCC
 * @ingroup drivers_clk
 * @brief @ref drivers_clk controller of the ST STM32L5 RCC.
 *
 * The oscillators, the PLL, the system clock and the bus clocks are clocks of the controller,
 * parents of the gated peripheral clocks. A peripheral with a kernel clock selection, a U(S)ART,
 * an I2C or an LPTIM, takes the input it selects as its parent, and a timer runs at twice its APB
 * clock when that one is divided. The other peripherals run on their bus clock.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clk_controller pbl_clk_stm32l5;
/** @endcond */

/** @brief Clock controller. */
#define STM32L5_RCC (&pbl_clk_stm32l5)

/**
 * @name Clock IDs
 * @{
 */
/** MSI oscillator, 4 MHz out of reset, which the LSE trims when it is its parent. */
#define STM32L5_CLK_MSI 0
/** HSI16 oscillator, 16 MHz. */
#define STM32L5_CLK_HSI16 1
/** HSE oscillator. */
#define STM32L5_CLK_HSE 2
/** LSI oscillator, 32 kHz. */
#define STM32L5_CLK_LSI 3
/** LSE oscillator. */
#define STM32L5_CLK_LSE 4
/** HSI48 oscillator, 48 MHz. */
#define STM32L5_CLK_HSI48 5
/** PLL source: MSI, HSI16 or HSE. */
#define STM32L5_CLK_PLLSRC 6
/** PLL P output. */
#define STM32L5_CLK_PLL_P 7
/** PLL Q output. */
#define STM32L5_CLK_PLL_Q 8
/** PLL R output. */
#define STM32L5_CLK_PLL_R 9
/** System clock, SYSCLK: MSI, HSI16, HSE or PLL R. */
#define STM32L5_CLK_SYS 10
/** AHB clock, HCLK, which also runs the CPU. */
#define STM32L5_CLK_HCLK 11
/** APB1 clock, PCLK1. */
#define STM32L5_CLK_PCLK1 12
/** APB2 clock, PCLK2. */
#define STM32L5_CLK_PCLK2 13
/** RTC kernel clock, from the LSE, the LSI or the HSE divided by 32. */
#define STM32L5_CLK_RTC 14
/** Gated peripheral clocks. */
#define STM32L5_CLK_DMA1    15
#define STM32L5_CLK_DMA2    16
#define STM32L5_CLK_DMAMUX1 17
#define STM32L5_CLK_FLASH   18
#define STM32L5_CLK_CRC     19
#define STM32L5_CLK_TSC     20
#define STM32L5_CLK_GTZC    21
#define STM32L5_CLK_GPIOA   22
#define STM32L5_CLK_GPIOB   23
#define STM32L5_CLK_GPIOC   24
#define STM32L5_CLK_GPIOD   25
#define STM32L5_CLK_GPIOE   26
#define STM32L5_CLK_GPIOF   27
#define STM32L5_CLK_GPIOG   28
#define STM32L5_CLK_GPIOH   29
#define STM32L5_CLK_ADC     30
#define STM32L5_CLK_AES     31
#define STM32L5_CLK_HASH    32
#define STM32L5_CLK_RNG     33
#define STM32L5_CLK_PKA     34
#define STM32L5_CLK_OTFDEC1 35
#define STM32L5_CLK_SDMMC1  36
#define STM32L5_CLK_FMC     37
#define STM32L5_CLK_OSPI1   38
#define STM32L5_CLK_TIM2    39
#define STM32L5_CLK_TIM3    40
#define STM32L5_CLK_TIM4    41
#define STM32L5_CLK_TIM5    42
#define STM32L5_CLK_TIM6    43
#define STM32L5_CLK_TIM7    44
#define STM32L5_CLK_RTCAPB  45
#define STM32L5_CLK_WWDG    46
#define STM32L5_CLK_SPI2    47
#define STM32L5_CLK_SPI3    48
#define STM32L5_CLK_USART2  49
#define STM32L5_CLK_USART3  50
#define STM32L5_CLK_UART4   51
#define STM32L5_CLK_UART5   52
#define STM32L5_CLK_I2C1    53
#define STM32L5_CLK_I2C2    54
#define STM32L5_CLK_I2C3    55
#define STM32L5_CLK_CRS     56
#define STM32L5_CLK_PWR     57
#define STM32L5_CLK_DAC1    58
#define STM32L5_CLK_OPAMP   59
#define STM32L5_CLK_LPTIM1  60
#define STM32L5_CLK_LPUART1 61
#define STM32L5_CLK_I2C4    62
#define STM32L5_CLK_LPTIM2  63
#define STM32L5_CLK_LPTIM3  64
#define STM32L5_CLK_FDCAN1  65
#define STM32L5_CLK_USBFS   66
#define STM32L5_CLK_UCPD1   67
#define STM32L5_CLK_SYSCFG  68
#define STM32L5_CLK_TIM1    69
#define STM32L5_CLK_SPI1    70
#define STM32L5_CLK_TIM8    71
#define STM32L5_CLK_USART1  72
#define STM32L5_CLK_TIM15   73
#define STM32L5_CLK_TIM16   74
#define STM32L5_CLK_TIM17   75
#define STM32L5_CLK_SAI1    76
#define STM32L5_CLK_SAI2    77
#define STM32L5_CLK_DFSDM1  78
/** @} */

/** @cond INTERNAL_HIDDEN */
#define PBL_CLK_STM32L5_NUM_CLKS 79
/** @endcond */

/** @brief STM32L5 RCC. */
struct pbl_clk_stm32l5 {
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
extern const struct pbl_clk_controller_ops pbl_clk_stm32l5_ops;
int pbl_clk_stm32l5_init(const struct pbl_device *dev);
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
#define PBL_CLK_STM32L5_DEFINE(sym, _name, _base, _pwr, _hse, _lse, ...)                          \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, PBL_CLK_STM32L5_NUM_CLKS);                                 \
  PBL_CLK_ASSIGNED_DEFINE(sym##_assigned, __VA_ARGS__);                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_stm32l5, struct pbl_clk_controller, ctrl) = {           \
    .ctrl =                                                                                       \
        PBL_CLK_CONTROLLER_INIT(sym, _name, pbl_clk_stm32l5_init, nullptr, &pbl_clk_stm32l5_ops), \
    .base = (_base),                                                                              \
    .pwr = (_pwr),                                                                                \
    .hse = _hse,                                                                                  \
    .lse = _lse,                                                                                  \
    .assigned = sym##_assigned,                                                                   \
  }

/** @} */
