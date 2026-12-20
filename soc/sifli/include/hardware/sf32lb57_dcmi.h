/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/* Register offsets */

#define SF32LB57_DCMI_CR_OFFSET        0x0000
#define SF32LB57_DCMI_SR_OFFSET        0x0004
#define SF32LB57_DCMI_RIS_OFFSET       0x0008
#define SF32LB57_DCMI_IE_OFFSET        0x000c
#define SF32LB57_DCMI_MIS_OFFSET       0x0010
#define SF32LB57_DCMI_ISC_OFFSET       0x0014
#define SF32LB57_DCMI_DR_OFFSET        0x0038
#define SF32LB57_DCMI_DMA_CR_OFFSET    0x0090
#define SF32LB57_DCMI_JPEG_BYTE_OFFSET 0x00a0

/* Register bit definitions */

#define DCMI_CR_CAPTURE  PBL_BIT(0)
#define DCMI_CR_CM       PBL_BIT(1)
#define DCMI_CR_JPEG     PBL_BIT(3)
#define DCMI_CR_PCKPOL   PBL_BIT(5)
#define DCMI_CR_HSPOL    PBL_BIT(6)
#define DCMI_CR_VSPOL    PBL_BIT(7)
#define DCMI_CR_EDM_MASK PBL_GENMASK(12, 10)
#define DCMI_CR_ENABLE   PBL_BIT(14)
#define DCMI_CR_RSTB     PBL_BIT(22)
#define DCMI_CR_RSTB_S   PBL_BIT(23)

#define DCMI_SR_FNE PBL_BIT(2)

/* RIS, IE, MIS and ISC */
#define DCMI_INT_FRAME         PBL_BIT(0)
#define DCMI_INT_OVR           PBL_BIT(1)
#define DCMI_INT_FSM_ERR       PBL_BIT(2)
#define DCMI_INT_VSYNC         PBL_BIT(3)
#define DCMI_INT_LINE          PBL_BIT(4)
#define DCMI_INT_PACK_SIZE_ERR PBL_BIT(5)
#define DCMI_INT_ALL           PBL_GENMASK(5, 0)

#define DCMI_DMA_CR_DMA_NUM_MASK PBL_GENMASK(4, 0)
