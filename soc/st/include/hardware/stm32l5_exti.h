/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

/* Register offsets of the first bank of lines, the trigger and pending ones of each other bank
   0x20 past the one before, the mask ones 0x10 */

#define STM32L5_EXTI_RTSR1_OFFSET  0x0000
#define STM32L5_EXTI_FTSR1_OFFSET  0x0004
#define STM32L5_EXTI_SWIER1_OFFSET 0x0008
#define STM32L5_EXTI_RPR1_OFFSET   0x000c
#define STM32L5_EXTI_FPR1_OFFSET   0x0010
#define STM32L5_EXTI_IMR1_OFFSET   0x0080

/* The registers of a line */
#define STM32L5_EXTI_RTSR_OFFSET(line)  (STM32L5_EXTI_RTSR1_OFFSET + ((line) / 32U) * 0x20U)
#define STM32L5_EXTI_FTSR_OFFSET(line)  (STM32L5_EXTI_FTSR1_OFFSET + ((line) / 32U) * 0x20U)
#define STM32L5_EXTI_SWIER_OFFSET(line) (STM32L5_EXTI_SWIER1_OFFSET + ((line) / 32U) * 0x20U)
#define STM32L5_EXTI_RPR_OFFSET(line)   (STM32L5_EXTI_RPR1_OFFSET + ((line) / 32U) * 0x20U)
#define STM32L5_EXTI_FPR_OFFSET(line)   (STM32L5_EXTI_FPR1_OFFSET + ((line) / 32U) * 0x20U)
#define STM32L5_EXTI_IMR_OFFSET(line)   (STM32L5_EXTI_IMR1_OFFSET + ((line) / 32U) * 0x10U)
