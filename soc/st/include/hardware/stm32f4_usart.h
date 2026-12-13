/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Register offsets */

#define STM32F4_USART_SR_OFFSET  0x00
#define STM32F4_USART_DR_OFFSET  0x04
#define STM32F4_USART_BRR_OFFSET 0x08
#define STM32F4_USART_CR1_OFFSET 0x0c
#define STM32F4_USART_CR2_OFFSET 0x10
#define STM32F4_USART_CR3_OFFSET 0x14

/* Register bit definitions, those of the STM32H7 USART without FIFOs but for CR1.UE */

#define STM32F4_USART_CR1_TXEIE PBL_BIT(7)
#define STM32F4_USART_CR1_UE    PBL_BIT(13)
