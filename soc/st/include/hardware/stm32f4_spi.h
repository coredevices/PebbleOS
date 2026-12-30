/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define STM32F4_SPI_CR1_OFFSET     0x00
#define STM32F4_SPI_CR2_OFFSET     0x04
#define STM32F4_SPI_SR_OFFSET      0x08
#define STM32F4_SPI_DR_OFFSET      0x0c
#define STM32F4_SPI_I2SCFGR_OFFSET 0x1c
#define STM32F4_SPI_I2SPR_OFFSET   0x20

#define SPI_CR1_CPHA     PBL_BIT(0)
#define SPI_CR1_CPOL     PBL_BIT(1)
#define SPI_CR1_MSTR     PBL_BIT(2)
#define SPI_CR1_BR_MASK  PBL_GENMASK(5, 3)
#define SPI_CR1_SPE      PBL_BIT(6)
#define SPI_CR1_LSBFIRST PBL_BIT(7)
#define SPI_CR1_SSI      PBL_BIT(8)
#define SPI_CR1_SSM      PBL_BIT(9)

#define SPI_CR2_RXDMAEN PBL_BIT(0)
#define SPI_CR2_TXDMAEN PBL_BIT(1)
#define SPI_CR2_ERRIE   PBL_BIT(5)
#define SPI_CR2_RXNEIE  PBL_BIT(6)
#define SPI_CR2_DS_MASK PBL_GENMASK(11, 8)
#define SPI_CR2_DS_8BIT 7U
#define SPI_CR2_FRXTH   PBL_BIT(12)

#define SPI_SR_RXNE PBL_BIT(0)
#define SPI_SR_TXE  PBL_BIT(1)
#define SPI_SR_OVR  PBL_BIT(6)
#define SPI_SR_BSY  PBL_BIT(7)

#define SPI_I2SCFGR_CKPOL            PBL_BIT(3)
#define SPI_I2SCFGR_I2SSTD_MASK      PBL_GENMASK(5, 4)
#define SPI_I2SCFGR_I2SSTD_MSB       1U
#define SPI_I2SCFGR_I2SCFG_MASK      PBL_GENMASK(9, 8)
#define SPI_I2SCFGR_I2SCFG_MASTER_RX 3U
#define SPI_I2SCFGR_I2SE             PBL_BIT(10)
#define SPI_I2SCFGR_I2SMOD           PBL_BIT(11)

#define SPI_I2SPR_I2SDIV_MASK PBL_GENMASK(7, 0)
#define SPI_I2SPR_ODD         PBL_BIT(8)
