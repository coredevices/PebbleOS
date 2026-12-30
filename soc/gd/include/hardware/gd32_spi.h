/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define GD32_SPI_CTL0_OFFSET   0x00U
#define GD32_SPI_CTL1_OFFSET   0x04U
#define GD32_SPI_STAT_OFFSET   0x08U
#define GD32_SPI_DATA_OFFSET   0x0cU
#define GD32_SPI_I2SCTL_OFFSET 0x1cU

#define SPI_CTL0_CKPH     PBL_BIT(0)
#define SPI_CTL0_CKPL     PBL_BIT(1)
#define SPI_CTL0_MSTMOD   PBL_BIT(2)
#define SPI_CTL0_PSC_MASK PBL_GENMASK(5, 3)
#define SPI_CTL0_SPIEN    PBL_BIT(6)
#define SPI_CTL0_LF       PBL_BIT(7)
#define SPI_CTL0_SWNSS    PBL_BIT(8)
#define SPI_CTL0_SWNSSEN  PBL_BIT(9)

#define SPI_CTL1_DMAREN PBL_BIT(0)
#define SPI_CTL1_DMATEN PBL_BIT(1)
#define SPI_CTL1_ERRIE  PBL_BIT(5)
#define SPI_CTL1_RBNEIE PBL_BIT(6)

#define SPI_STAT_RBNE    PBL_BIT(0)
#define SPI_STAT_TBE     PBL_BIT(1)
#define SPI_STAT_RXORERR PBL_BIT(6)
#define SPI_STAT_TRANS   PBL_BIT(7)
