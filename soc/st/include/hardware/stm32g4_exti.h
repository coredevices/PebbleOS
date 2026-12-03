/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

/* Register offsets of the first bank of lines, each other bank 0x20 past the one before */

#define STM32G4_EXTI_IMR1_OFFSET   0x0000
#define STM32G4_EXTI_RTSR1_OFFSET  0x0008
#define STM32G4_EXTI_FTSR1_OFFSET  0x000c
#define STM32G4_EXTI_SWIER1_OFFSET 0x0010
#define STM32G4_EXTI_PR1_OFFSET    0x0014

/* The registers of a line */
#define STM32G4_EXTI_IMR_OFFSET(line)   (STM32G4_EXTI_IMR1_OFFSET + ((line) / 32U) * 0x20U)
#define STM32G4_EXTI_RTSR_OFFSET(line)  (STM32G4_EXTI_RTSR1_OFFSET + ((line) / 32U) * 0x20U)
#define STM32G4_EXTI_FTSR_OFFSET(line)  (STM32G4_EXTI_FTSR1_OFFSET + ((line) / 32U) * 0x20U)
#define STM32G4_EXTI_SWIER_OFFSET(line) (STM32G4_EXTI_SWIER1_OFFSET + ((line) / 32U) * 0x20U)
#define STM32G4_EXTI_PR_OFFSET(line)    (STM32G4_EXTI_PR1_OFFSET + ((line) / 32U) * 0x20U)
