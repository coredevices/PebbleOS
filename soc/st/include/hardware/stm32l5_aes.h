/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define STM32L5_AES_CR_OFFSET    0x0000
#define STM32L5_AES_SR_OFFSET    0x0004
#define STM32L5_AES_DINR_OFFSET  0x0008
#define STM32L5_AES_DOUTR_OFFSET 0x000c
/* KEYR0 to KEYR3, the low half of a 256-bit key */
#define STM32L5_AES_KEYR0_OFFSET 0x0010
/* KEYR4 to KEYR7, the high half of a 256-bit key */
#define STM32L5_AES_KEYR4_OFFSET 0x0030

#define AES_CR_EN              PBL_BIT(0)
#define AES_CR_MODE_MASK       PBL_GENMASK(4, 3)
#define AES_CR_MODE_ENCRYPT    0U
#define AES_CR_MODE_KEY_DERIVE 1U
#define AES_CR_MODE_DECRYPT    2U
#define AES_CR_CCFC            PBL_BIT(7)
#define AES_CR_ERRC            PBL_BIT(8)
#define AES_CR_KEYSIZE         PBL_BIT(18)

#define AES_SR_CCF   PBL_BIT(0)
#define AES_SR_RDERR PBL_BIT(1)
#define AES_SR_WRERR PBL_BIT(2)
