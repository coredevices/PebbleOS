/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk/driver.h>

/**
 * @defgroup drivers_clk_gd32e50x GD32E50x RCU
 * @ingroup drivers_clk
 * @brief @ref drivers_clk controller of the GigaDevice GD32E50x Reset and Clock Unit.
 *
 * The system clock, CK_SYS, runs on the internal 8 MHz oscillator, on the high speed crystal
 * oscillator or on the PLL, which multiplies the internal oscillator halved or the output of
 * PREDV0. That one divides the crystal oscillator or PLL1. It divides into the AHB clock, which
 * runs the CPU, and that into the two APB clocks. Each peripheral has a gate on its bus clock, and
 * a timer counts twice its APB clock when that one is divided.
 *
 * PLL1 and PLL2 multiply the crystal oscillator divided by PREDV1. The USB PLL, the 480 MHz of the
 * high-speed USB PHY, multiplies its own pre-divider, on the crystal oscillator or on the internal
 * 48 MHz oscillator. The RTC counts the low speed crystal oscillator, the internal 40 kHz
 * oscillator or the high speed one divided by 128: its clock and the low speed oscillator are in
 * the backup domain, which keeps them over a reset. Selecting another source for the RTC resets
 * that domain, and is refused while the RTC clock is enabled.
 *
 * The PLL runs the system clock in high-drive mode, which the controller enters through the PMU.
 *
 * Not supported: the 48 MHz oscillator as the source of the PLL, PLL1 and PLL2, PLL1 as the source
 * of the USB PLL, the trimming of the 48 MHz oscillator, the clock outputs, and the dividers and
 * selectors of the ADC, I2S, full-speed USB and SHRTIMER clocks.
 * @{
 */

/**
 * @name Clock IDs
 * @{
 */
/** Internal 8 MHz RC oscillator. */
#define GD32E50X_CLK_IRC8M 0
/** High speed crystal oscillator, or its external clock. */
#define GD32E50X_CLK_HXTAL 1
/** PLL pre-divider, on HXTAL or PLL1. */
#define GD32E50X_CLK_PREDV0 2
/** PLL: IRC8M halved or PREDV0. */
#define GD32E50X_CLK_PLL 3
/** System clock, CK_SYS: IRC8M, HXTAL or the PLL. */
#define GD32E50X_CLK_SYS 4
/** AHB clock, which also runs the CPU. */
#define GD32E50X_CLK_AHB 5
/** APB1 clock. */
#define GD32E50X_CLK_APB1 6
/** APB2 clock. */
#define GD32E50X_CLK_APB2 7
/** @} */

/**
 * @name Peripheral clock IDs
 * @{
 */
#define GD32E50X_CLK_DMA0     8
#define GD32E50X_CLK_DMA1     9
#define GD32E50X_CLK_CRC      10
#define GD32E50X_CLK_EXMC     11
#define GD32E50X_CLK_USBHS    12
#define GD32E50X_CLK_ULPI     13
#define GD32E50X_CLK_ENET     14
#define GD32E50X_CLK_ENETTX   15
#define GD32E50X_CLK_ENETRX   16
#define GD32E50X_CLK_TMU      17
#define GD32E50X_CLK_SQPI     18
#define GD32E50X_CLK_AF       19
#define GD32E50X_CLK_GPIOA    20
#define GD32E50X_CLK_GPIOB    21
#define GD32E50X_CLK_GPIOC    22
#define GD32E50X_CLK_GPIOD    23
#define GD32E50X_CLK_GPIOE    24
#define GD32E50X_CLK_GPIOF    25
#define GD32E50X_CLK_GPIOG    26
#define GD32E50X_CLK_ADC0     27
#define GD32E50X_CLK_ADC1     28
#define GD32E50X_CLK_TIMER0   29
#define GD32E50X_CLK_SPI0     30
#define GD32E50X_CLK_TIMER7   31
#define GD32E50X_CLK_USART0   32
#define GD32E50X_CLK_TIMER8   33
#define GD32E50X_CLK_TIMER9   34
#define GD32E50X_CLK_TIMER10  35
#define GD32E50X_CLK_USART5   36
#define GD32E50X_CLK_SHRTIMER 37
#define GD32E50X_CLK_CMP      38
#define GD32E50X_CLK_TIMER1   39
#define GD32E50X_CLK_TIMER2   40
#define GD32E50X_CLK_TIMER3   41
#define GD32E50X_CLK_TIMER4   42
#define GD32E50X_CLK_TIMER5   43
#define GD32E50X_CLK_TIMER6   44
#define GD32E50X_CLK_TIMER11  45
#define GD32E50X_CLK_TIMER12  46
#define GD32E50X_CLK_TIMER13  47
#define GD32E50X_CLK_WWDGT    48
#define GD32E50X_CLK_SPI1     49
#define GD32E50X_CLK_SPI2     50
#define GD32E50X_CLK_USART1   51
#define GD32E50X_CLK_USART2   52
#define GD32E50X_CLK_UART3    53
#define GD32E50X_CLK_UART4    54
#define GD32E50X_CLK_I2C0     55
#define GD32E50X_CLK_I2C1     56
#define GD32E50X_CLK_I2C2     57
#define GD32E50X_CLK_CAN0     58
#define GD32E50X_CLK_CAN1     59
#define GD32E50X_CLK_BKPI     60
#define GD32E50X_CLK_PMU      61
#define GD32E50X_CLK_DAC      62
#define GD32E50X_CLK_CTC      63
#define GD32E50X_CLK_CAN2     64
/** Internal 40 kHz RC oscillator. */
#define GD32E50X_CLK_IRC40K 65
/** Internal 48 MHz RC oscillator. */
#define GD32E50X_CLK_IRC48M 66
/** USB PLL pre-divider, on HXTAL or IRC48M. */
#define GD32E50X_CLK_USBPREDV 67
/** USB PLL, on its pre-divider: the 480 MHz of the high-speed USB PHY. */
#define GD32E50X_CLK_PLLUSB 68
/** Pre-divider of PLL1 and PLL2, on HXTAL. */
#define GD32E50X_CLK_PREDV1 69
/** PLL1, on PREDV1. */
#define GD32E50X_CLK_PLL1 70
/** PLL2, on PREDV1. */
#define GD32E50X_CLK_PLL2 71
/** Low speed crystal oscillator, or its external clock. */
#define GD32E50X_CLK_LXTAL 72
/** RTC clock: LXTAL, IRC40K or HXTAL divided by 128. */
#define GD32E50X_CLK_RTC 73
/** @} */

/** @cond INTERNAL_HIDDEN */
#define PBL_CLK_GD32E50X_NUM_CLKS 74

struct pbl_clk_gd32e50x_state {
  bool sys_on_pll;
};

extern const struct pbl_clk_controller pbl_clk_gd32e50x;
extern const struct pbl_clk_controller_ops pbl_clk_gd32e50x_ops;
int pbl_clk_gd32e50x_init(const struct pbl_device *dev);
/** @endcond */

/** @brief Clock controller. */
#define GD32E50X_RCU (&pbl_clk_gd32e50x)

/** @brief GD32E50x RCU. */
struct pbl_clk_gd32e50x {
  /** Clock controller. */
  struct pbl_clk_controller ctrl;
  /** Runtime state. */
  struct pbl_clk_gd32e50x_state *state;
  /** Registers. */
  uintptr_t base;
  /** PMU registers. */
  uintptr_t pmu;
  /** Crystal or external clock of HXTAL, or none. */
  struct pbl_clk hxtal;
  /** Crystal or external clock of LXTAL, or none. */
  struct pbl_clk lxtal;
  /** Assigned clocks, ending with an empty entry. */
  const struct pbl_clk_assigned *assigned;
};

/**
 * @brief Define the RCU.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers.
 * @param _pmu PMU registers.
 * @param _hxtal Crystal or external clock of HXTAL, from PBL_CLK(), or PBL_CLK_NONE.
 * @param _lxtal Crystal or external clock of LXTAL, from PBL_CLK(), or PBL_CLK_NONE.
 * @param ... Assigned clocks, PBL_CLK_ASSIGNED() initializers.
 */
#define PBL_CLK_GD32E50X_DEFINE(sym, _name, _base, _pmu, _hxtal, _lxtal, ...)            \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, PBL_CLK_GD32E50X_NUM_CLKS);                       \
  PBL_CLK_ASSIGNED_DEFINE(sym##_assigned, __VA_ARGS__);                                  \
  static struct pbl_clk_gd32e50x_state sym##_gd32e50x_state;                             \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_gd32e50x, struct pbl_clk_controller, ctrl) = { \
    .ctrl = PBL_CLK_CONTROLLER_INIT(sym, _name, pbl_clk_gd32e50x_init, nullptr,          \
                                    &pbl_clk_gd32e50x_ops),                              \
    .state = &sym##_gd32e50x_state,                                                      \
    .base = (_base),                                                                     \
    .pmu = (_pmu),                                                                       \
    .hxtal = _hxtal,                                                                     \
    .lxtal = _lxtal,                                                                     \
    .assigned = sym##_assigned,                                                          \
  }

/** @} */
