/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define STM32F4_I2C_CR1_OFFSET   0x00
#define STM32F4_I2C_CR2_OFFSET   0x04
#define STM32F4_I2C_DR_OFFSET    0x10
#define STM32F4_I2C_SR1_OFFSET   0x14
#define STM32F4_I2C_SR2_OFFSET   0x18
#define STM32F4_I2C_CCR_OFFSET   0x1c
#define STM32F4_I2C_TRISE_OFFSET 0x20

#define I2C_CR1_PE    PBL_BIT(0)
#define I2C_CR1_START PBL_BIT(8)
#define I2C_CR1_STOP  PBL_BIT(9)
#define I2C_CR1_ACK   PBL_BIT(10)
#define I2C_CR1_POS   PBL_BIT(11)
#define I2C_CR1_SWRST PBL_BIT(15)

#define I2C_CR2_FREQ_MASK PBL_GENMASK(5, 0)
#define I2C_CR2_ITERREN   PBL_BIT(8)
#define I2C_CR2_ITEVTEN   PBL_BIT(9)
#define I2C_CR2_ITBUFEN   PBL_BIT(10)

#define I2C_SR1_SB   PBL_BIT(0)
#define I2C_SR1_ADDR PBL_BIT(1)
#define I2C_SR1_BTF  PBL_BIT(2)
#define I2C_SR1_RXNE PBL_BIT(6)
#define I2C_SR1_TXE  PBL_BIT(7)
#define I2C_SR1_BERR PBL_BIT(8)
#define I2C_SR1_ARLO PBL_BIT(9)
#define I2C_SR1_AF   PBL_BIT(10)
#define I2C_SR1_OVR  PBL_BIT(11)

#define I2C_SR2_BUSY PBL_BIT(1)

#define I2C_CCR_CCR_MASK PBL_GENMASK(11, 0)
#define I2C_CCR_FS       PBL_BIT(15)

#define I2C_TRISE_MASK PBL_GENMASK(5, 0)
