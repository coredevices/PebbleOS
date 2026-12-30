/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Register offsets */

#define STM32_TIM_CR1_OFFSET   0x0000
#define STM32_TIM_DIER_OFFSET  0x000c
#define STM32_TIM_SR_OFFSET    0x0010
#define STM32_TIM_EGR_OFFSET   0x0014
#define STM32_TIM_CCMR1_OFFSET 0x0018
#define STM32_TIM_CCER_OFFSET  0x0020
#define STM32_TIM_CNT_OFFSET   0x0024
#define STM32_TIM_PSC_OFFSET   0x0028
#define STM32_TIM_ARR_OFFSET   0x002c
#define STM32_TIM_CCR1_OFFSET  0x0034
#define STM32_TIM_BDTR_OFFSET  0x0044

#define STM32_TIM_CCR_OFFSET(ch)  (STM32_TIM_CCR1_OFFSET + 4U * (ch))
#define STM32_TIM_CCMR_OFFSET(ch) (STM32_TIM_CCMR1_OFFSET + 4U * ((ch) / 2U))

/* Register bit definitions */

#define TIM_CR1_CEN  PBL_BIT(0)
#define TIM_CR1_ARPE PBL_BIT(7)

#define TIM_DIER_CC1IE PBL_BIT(1)

#define TIM_SR_CC1IF PBL_BIT(1)

#define TIM_EGR_UG   PBL_BIT(0)
#define TIM_EGR_CC1G PBL_BIT(1)

/* Output compare fields of channel ch, two to a CCMR register */
#define TIM_CCMR_CCS_MASK(ch)  PBL_GENMASK(1U + 8U * ((ch) % 2U), 8U * ((ch) % 2U))
#define TIM_CCMR_OCPE(ch)      PBL_BIT(3U + 8U * ((ch) % 2U))
#define TIM_CCMR_OCM_MASK(ch)  PBL_GENMASK(6U + 8U * ((ch) % 2U), 4U + 8U * ((ch) % 2U))
#define TIM_CCMR_OCM_FORCE_LOW 4U
#define TIM_CCMR_OCM_PWM1      6U

#define TIM_CCER_CCE(ch)  PBL_BIT(4U * (ch))
#define TIM_CCER_CCP(ch)  PBL_BIT(4U * (ch) + 1U)
#define TIM_CCER_CCNE(ch) PBL_BIT(4U * (ch) + 2U)

#define TIM_BDTR_MOE PBL_BIT(15)

#define TIM_PSC_MASK PBL_GENMASK(15, 0)

#define TIM_NUM_CHANNELS 4U
