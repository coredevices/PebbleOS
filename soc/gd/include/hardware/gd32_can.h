/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

// The controller has the registers of the bxCAN, named here as that core names them
#define CAN_MCR       0x000U
#define CAN_MSR       0x004U
#define CAN_TSR       0x008U
#define CAN_RF0R      0x00cU
#define CAN_IER       0x014U
#define CAN_ESR       0x018U
#define CAN_BTR       0x01cU
#define CAN_TIR(n)    (0x180U + ((n) * 0x10U))
#define CAN_TDTR(n)   (0x184U + ((n) * 0x10U))
#define CAN_TDLR(n)   (0x188U + ((n) * 0x10U))
#define CAN_TDHR(n)   (0x18cU + ((n) * 0x10U))
#define CAN_RI0R      0x1b0U
#define CAN_RDT0R     0x1b4U
#define CAN_RDL0R     0x1b8U
#define CAN_RDH0R     0x1bcU
#define CAN_FMR       0x200U
#define CAN_FM1R      0x204U
#define CAN_FS1R      0x20cU
#define CAN_FFA1R     0x214U
#define CAN_FA1R      0x21cU
#define CAN_FR1(bank) (0x240U + ((bank) * 8U))
#define CAN_FR2(bank) (0x244U + ((bank) * 8U))

#define CAN_MCR_INRQ PBL_BIT(0)
#define CAN_MCR_TXFP PBL_BIT(2)
#define CAN_MCR_RFLM PBL_BIT(3)
#define CAN_MCR_NART PBL_BIT(4)
#define CAN_MCR_ABOM PBL_BIT(6)

#define CAN_MSR_INAK PBL_BIT(0)
#define CAN_MSR_ERRI PBL_BIT(2)

#define CAN_TSR_RQCP(n) PBL_BIT((n) * 8U)
#define CAN_TSR_TXOK(n) PBL_BIT(((n) * 8U) + 1U)
#define CAN_TSR_ALST(n) PBL_BIT(((n) * 8U) + 2U)
#define CAN_TSR_ABRQ(n) PBL_BIT(((n) * 8U) + 7U)
#define CAN_TSR_TME(n)  PBL_BIT(26U + (n))

#define CAN_RF0R_FMP_MASK PBL_GENMASK(1, 0)
#define CAN_RF0R_FOVR     PBL_BIT(4)
#define CAN_RF0R_RFOM     PBL_BIT(5)

#define CAN_IER_TMEIE  PBL_BIT(0)
#define CAN_IER_FMPIE0 PBL_BIT(1)
#define CAN_IER_FOVIE0 PBL_BIT(3)
#define CAN_IER_EWGIE  PBL_BIT(8)
#define CAN_IER_EPVIE  PBL_BIT(9)
#define CAN_IER_BOFIE  PBL_BIT(10)
#define CAN_IER_LECIE  PBL_BIT(11)
#define CAN_IER_ERRIE  PBL_BIT(15)

#define CAN_ESR_EWGF     PBL_BIT(0)
#define CAN_ESR_EPVF     PBL_BIT(1)
#define CAN_ESR_BOFF     PBL_BIT(2)
#define CAN_ESR_LEC_MASK PBL_GENMASK(6, 4)
#define CAN_ESR_TEC_MASK PBL_GENMASK(23, 16)
#define CAN_ESR_REC_MASK PBL_GENMASK(31, 24)

#define CAN_BTR_BRP_MASK PBL_GENMASK(9, 0)
#define CAN_BTR_TS1_MASK PBL_GENMASK(19, 16)
#define CAN_BTR_TS2_MASK PBL_GENMASK(22, 20)
#define CAN_BTR_SJW_MASK PBL_GENMASK(25, 24)
#define CAN_BTR_LBKM     PBL_BIT(30)
#define CAN_BTR_SILM     PBL_BIT(31)

// The identifier registers of the mailboxes, of the FIFO and of the 32-bit filters
#define CAN_ID_TXRQ      PBL_BIT(0)
#define CAN_ID_RTR       PBL_BIT(1)
#define CAN_ID_IDE       PBL_BIT(2)
#define CAN_ID_EXID_MASK PBL_GENMASK(31, 3)
#define CAN_ID_STID_MASK PBL_GENMASK(31, 21)

#define CAN_DT_DLC_MASK PBL_GENMASK(3, 0)

#define CAN_FMR_FINIT PBL_BIT(0)

#define CAN_LEC_STUFF         1U
#define CAN_LEC_FORM          2U
#define CAN_LEC_ACK           3U
#define CAN_LEC_BIT_RECESSIVE 4U
#define CAN_LEC_BIT_DOMINANT  5U
#define CAN_LEC_CRC           6U
#define CAN_LEC_NONE          7U
