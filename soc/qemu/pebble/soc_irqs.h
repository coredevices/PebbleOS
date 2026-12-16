/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! QEMU Pebble machine IRQ lines.

#pragma once

// The interrupts of the NVIC, or one more for the PLIC, where source 0 is none
#ifdef CONFIG_RISCV_PLIC
#define PBL_SOC_IRQN_LINE(n) ((n) + 1)
#else
#define PBL_SOC_IRQN_LINE(n) (n)
#endif

#define PBL_SOC_IRQN_TIMER0   PBL_SOC_IRQN_LINE(3)
#define PBL_SOC_IRQN_TIMER1   PBL_SOC_IRQN_LINE(4)
#define PBL_SOC_IRQN_RTC      PBL_SOC_IRQN_LINE(5)
#define PBL_SOC_IRQN_WATCHDOG PBL_SOC_IRQN_LINE(11)
