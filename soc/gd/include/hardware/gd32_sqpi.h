/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define GD32_SQPI_INIT_OFFSET 0x00U
#define GD32_SQPI_RCMD_OFFSET 0x04U
#define GD32_SQPI_WCMD_OFFSET 0x08U

#define SQPI_INIT_CMDBIT_MASK  PBL_GENMASK(17, 16)
#define SQPI_INIT_CMDBIT_8     0x1U
#define SQPI_INIT_CLKDIV_MASK  PBL_GENMASK(23, 18)
#define SQPI_INIT_ADDRBIT_MASK PBL_GENMASK(28, 24)

// The same fields in RCMD and WCMD
#define SQPI_CMD_CMD_MASK       PBL_GENMASK(15, 0)
#define SQPI_CMD_WAITCYCLE_MASK PBL_GENMASK(19, 16)
#define SQPI_CMD_MODE_MASK      PBL_GENMASK(22, 20)
#define SQPI_CMD_MODE_SSQ       0x0U
#define SQPI_CMD_MODE_SSS       0x1U
#define SQPI_CMD_MODE_SQQ       0x2U
#define SQPI_CMD_MODE_QQQ       0x3U
#define SQPI_CMD_MODE_SSD       0x4U
#define SQPI_CMD_MODE_SDD       0x5U

#define SQPI_WCMD_SCMD PBL_BIT(31)
