/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk/driver.h>

/**
 * @defgroup drivers_clk_stm32g4 STM32G4 RCC
 * @ingroup drivers_clk
 * @brief @ref drivers_clk controller of the ST STM32G4 RCC.
 *
 * The oscillators, the PLL, the system clock and the bus clocks are clocks of the controller,
 * parents of the gated peripheral clocks. A peripheral with a kernel clock selection, a U(S)ART,
 * an I2C or LPTIM1, takes the input it selects as its parent, and a timer runs at twice its APB
 * clock when that one is divided. The other peripherals run on their bus clock.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clk_controller pbl_clk_stm32g4;
/** @endcond */

/** @brief Clock controller. */
#define STM32G4_RCC (&pbl_clk_stm32g4)

/**
 * @name Clock IDs
 * @{
 */
/** HSI16 oscillator, 16 MHz. */
#define STM32G4_CLK_HSI16 0
/** HSE oscillator. */
#define STM32G4_CLK_HSE 1
/** LSI oscillator, 32 kHz. */
#define STM32G4_CLK_LSI 2
/** LSE oscillator. */
#define STM32G4_CLK_LSE 3
/** HSI48 oscillator, 48 MHz. */
#define STM32G4_CLK_HSI48 4
/** PLL source: HSI16 or HSE. */
#define STM32G4_CLK_PLLSRC 5
/** PLL P output. */
#define STM32G4_CLK_PLL_P 6
/** PLL Q output. */
#define STM32G4_CLK_PLL_Q 7
/** PLL R output. */
#define STM32G4_CLK_PLL_R 8
/** System clock, SYSCLK: HSI16, HSE or PLL R. */
#define STM32G4_CLK_SYS 9
/** AHB clock, HCLK, which also runs the CPU. */
#define STM32G4_CLK_HCLK 10
/** APB1 clock, PCLK1. */
#define STM32G4_CLK_PCLK1 11
/** APB2 clock, PCLK2. */
#define STM32G4_CLK_PCLK2 12
/** RTC kernel clock, from the LSE, the LSI or the HSE divided by 32. */
#define STM32G4_CLK_RTC 13
/** Gated peripheral clocks. */
#define STM32G4_CLK_DMA1    14
#define STM32G4_CLK_DMA2    15
#define STM32G4_CLK_DMAMUX1 16
#define STM32G4_CLK_CORDIC  17
#define STM32G4_CLK_FMAC    18
#define STM32G4_CLK_FLASH   19
#define STM32G4_CLK_CRC     20
#define STM32G4_CLK_GPIOA   21
#define STM32G4_CLK_GPIOB   22
#define STM32G4_CLK_GPIOC   23
#define STM32G4_CLK_GPIOD   24
#define STM32G4_CLK_GPIOE   25
#define STM32G4_CLK_GPIOF   26
#define STM32G4_CLK_GPIOG   27
#define STM32G4_CLK_ADC12   28
#define STM32G4_CLK_ADC345  29
#define STM32G4_CLK_DAC1    30
#define STM32G4_CLK_DAC2    31
#define STM32G4_CLK_DAC3    32
#define STM32G4_CLK_DAC4    33
#define STM32G4_CLK_AES     34
#define STM32G4_CLK_RNG     35
#define STM32G4_CLK_FMC     36
#define STM32G4_CLK_QSPI    37
#define STM32G4_CLK_TIM2    38
#define STM32G4_CLK_TIM3    39
#define STM32G4_CLK_TIM4    40
#define STM32G4_CLK_TIM5    41
#define STM32G4_CLK_TIM6    42
#define STM32G4_CLK_TIM7    43
#define STM32G4_CLK_CRS     44
#define STM32G4_CLK_RTCAPB  45
#define STM32G4_CLK_WWDG    46
#define STM32G4_CLK_SPI2    47
#define STM32G4_CLK_SPI3    48
#define STM32G4_CLK_USART2  49
#define STM32G4_CLK_USART3  50
#define STM32G4_CLK_UART4   51
#define STM32G4_CLK_UART5   52
#define STM32G4_CLK_I2C1    53
#define STM32G4_CLK_I2C2    54
#define STM32G4_CLK_USB     55
#define STM32G4_CLK_FDCAN   56
#define STM32G4_CLK_PWR     57
#define STM32G4_CLK_I2C3    58
#define STM32G4_CLK_LPTIM1  59
#define STM32G4_CLK_LPUART1 60
#define STM32G4_CLK_I2C4    61
#define STM32G4_CLK_UCPD1   62
#define STM32G4_CLK_SYSCFG  63
#define STM32G4_CLK_TIM1    64
#define STM32G4_CLK_SPI1    65
#define STM32G4_CLK_TIM8    66
#define STM32G4_CLK_USART1  67
#define STM32G4_CLK_SPI4    68
#define STM32G4_CLK_TIM15   69
#define STM32G4_CLK_TIM16   70
#define STM32G4_CLK_TIM17   71
#define STM32G4_CLK_TIM20   72
#define STM32G4_CLK_SAI1    73
#define STM32G4_CLK_HRTIM1  74
/** @} */

/** @cond INTERNAL_HIDDEN */
#define PBL_CLK_STM32G4_NUM_CLKS 75
/** @endcond */

/** @brief STM32G4 RCC. */
struct pbl_clk_stm32g4 {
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
extern const struct pbl_clk_controller_ops pbl_clk_stm32g4_ops;
int pbl_clk_stm32g4_init(const struct pbl_device *dev);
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
#define PBL_CLK_STM32G4_DEFINE(sym, _name, _base, _pwr, _hse, _lse, ...)                          \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, PBL_CLK_STM32G4_NUM_CLKS);                                 \
  PBL_CLK_ASSIGNED_DEFINE(sym##_assigned, __VA_ARGS__);                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_stm32g4, struct pbl_clk_controller, ctrl) = {           \
    .ctrl =                                                                                       \
        PBL_CLK_CONTROLLER_INIT(sym, _name, pbl_clk_stm32g4_init, nullptr, &pbl_clk_stm32g4_ops), \
    .base = (_base),                                                                              \
    .pwr = (_pwr),                                                                                \
    .hse = _hse,                                                                                  \
    .lse = _lse,                                                                                  \
    .assigned = sym##_assigned,                                                                   \
  }

/** @} */
