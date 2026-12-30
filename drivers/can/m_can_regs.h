/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

// The registers up to 0x80 are those of the core; the STM32L5 integration has its own above, and a
// message RAM of fixed layout

#define M_CAN_DBTP_OFFSET   0x000c
#define M_CAN_TEST_OFFSET   0x0010
#define M_CAN_CCCR_OFFSET   0x0018
#define M_CAN_NBTP_OFFSET   0x001c
#define M_CAN_ECR_OFFSET    0x0040
#define M_CAN_PSR_OFFSET    0x0044
#define M_CAN_TDCR_OFFSET   0x0048
#define M_CAN_IR_OFFSET     0x0050
#define M_CAN_IE_OFFSET     0x0054
#define M_CAN_ILS_OFFSET    0x0058
#define M_CAN_ILE_OFFSET    0x005c
#define M_CAN_RXGFC_OFFSET  0x0080
#define M_CAN_RXF0S_OFFSET  0x0090
#define M_CAN_RXF0A_OFFSET  0x0094
#define M_CAN_TXBC_OFFSET   0x00c0
#define M_CAN_TXFQS_OFFSET  0x00c4
#define M_CAN_TXBAR_OFFSET  0x00cc
#define M_CAN_TXBCR_OFFSET  0x00d0
#define M_CAN_TXBTO_OFFSET  0x00d4
#define M_CAN_TXBCF_OFFSET  0x00d8
#define M_CAN_TXBTIE_OFFSET 0x00dc
#define M_CAN_TXBCIE_OFFSET 0x00e0

#define FDCAN_DBTP_DSJW_MASK   PBL_GENMASK(3, 0)
#define FDCAN_DBTP_DTSEG2_MASK PBL_GENMASK(7, 4)
#define FDCAN_DBTP_DTSEG1_MASK PBL_GENMASK(12, 8)
#define FDCAN_DBTP_DBRP_MASK   PBL_GENMASK(20, 16)
#define FDCAN_DBTP_TDC         PBL_BIT(23)

#define FDCAN_TDCR_TDCO_MASK PBL_GENMASK(14, 8)

#define FDCAN_TEST_LBCK PBL_BIT(4)

#define FDCAN_CCCR_INIT PBL_BIT(0)
#define FDCAN_CCCR_CCE  PBL_BIT(1)
#define FDCAN_CCCR_MON  PBL_BIT(5)
#define FDCAN_CCCR_DAR  PBL_BIT(6)
#define FDCAN_CCCR_TEST PBL_BIT(7)
#define FDCAN_CCCR_FDOE PBL_BIT(8)
#define FDCAN_CCCR_BRSE PBL_BIT(9)
#define FDCAN_CCCR_NISO PBL_BIT(15)

#define FDCAN_NBTP_NTSEG2_MASK PBL_GENMASK(6, 0)
#define FDCAN_NBTP_NTSEG1_MASK PBL_GENMASK(15, 8)
#define FDCAN_NBTP_NBRP_MASK   PBL_GENMASK(24, 16)
#define FDCAN_NBTP_NSJW_MASK   PBL_GENMASK(31, 25)

#define FDCAN_ECR_TEC_MASK PBL_GENMASK(7, 0)
#define FDCAN_ECR_REC_MASK PBL_GENMASK(14, 8)

#define FDCAN_PSR_LEC_MASK  PBL_GENMASK(2, 0)
#define FDCAN_PSR_EP        PBL_BIT(5)
#define FDCAN_PSR_EW        PBL_BIT(6)
#define FDCAN_PSR_BO        PBL_BIT(7)
#define FDCAN_PSR_DLEC_MASK PBL_GENMASK(10, 8)

/* Last error codes */
#define FDCAN_LEC_STUFF 1U
#define FDCAN_LEC_FORM  2U
#define FDCAN_LEC_ACK   3U
#define FDCAN_LEC_BIT1  4U
#define FDCAN_LEC_BIT0  5U
#define FDCAN_LEC_CRC   6U

#define FDCAN_IR_RF0N PBL_BIT(0)
#define FDCAN_IR_RF0L PBL_BIT(2)
#define FDCAN_IR_TC   PBL_BIT(7)
#define FDCAN_IR_TCF  PBL_BIT(8)
#define FDCAN_IR_EP   PBL_BIT(17)
#define FDCAN_IR_EW   PBL_BIT(18)
#define FDCAN_IR_BO   PBL_BIT(19)
#define FDCAN_IR_PEA  PBL_BIT(21)
#define FDCAN_IR_PED  PBL_BIT(22)
#define FDCAN_IR_ALL  PBL_GENMASK(23, 0)

#define FDCAN_ILE_EINT0 PBL_BIT(0)

#define FDCAN_RXGFC_ANFS_MASK PBL_GENMASK(5, 4)
#define FDCAN_RXGFC_ANFE_MASK PBL_GENMASK(3, 2)
#define FDCAN_RXGFC_LSS_MASK  PBL_GENMASK(20, 16)
#define FDCAN_RXGFC_LSE_MASK  PBL_GENMASK(27, 24)
/* What becomes of the frames no filter matches */
#define FDCAN_RXGFC_ANF_FIFO0  0U
#define FDCAN_RXGFC_ANF_REJECT 2U

#define FDCAN_RXF0S_F0FL_MASK PBL_GENMASK(3, 0)
#define FDCAN_RXF0S_F0GI_MASK PBL_GENMASK(9, 8)

#define FDCAN_TXFQS_TFQPI_MASK PBL_GENMASK(17, 16)
#define FDCAN_TXFQS_TFQF       PBL_BIT(21)

/* The clock divider, after the registers of the core */
#define M_CAN_CKDIV_OFFSET 0x0100

/* Message RAM: its fixed layout, in bytes */
#define FDCAN_MRAM_FLS_OFFSET 0x0000
#define FDCAN_MRAM_FLE_OFFSET 0x0070
#define FDCAN_MRAM_RF0_OFFSET 0x00b0
#define FDCAN_MRAM_TFQ_OFFSET 0x0278
#define FDCAN_MRAM_SIZE       0x0350

#define FDCAN_MRAM_NUM_FLS 28U
#define FDCAN_MRAM_NUM_FLE 8U
#define FDCAN_MRAM_NUM_TFQ 3U
/* Receive and transmit elements: two header words and 64 data bytes */
#define FDCAN_MRAM_ELEM_SIZE 72U

/* First header word of the receive and transmit elements */
#define FDCAN_ELEM_ID_MASK      PBL_GENMASK(28, 0)
#define FDCAN_ELEM_STD_ID_SHIFT 18U
#define FDCAN_ELEM_RTR          PBL_BIT(29)
#define FDCAN_ELEM_XTD          PBL_BIT(30)
#define FDCAN_ELEM_ESI          PBL_BIT(31)
/* Second one */
#define FDCAN_ELEM_DLC_MASK PBL_GENMASK(19, 16)
#define FDCAN_ELEM_BRS      PBL_BIT(20)
#define FDCAN_ELEM_FDF      PBL_BIT(21)

/* Standard filter element */
#define FDCAN_SFE_SFID2_MASK PBL_GENMASK(10, 0)
#define FDCAN_SFE_SFID1_MASK PBL_GENMASK(26, 16)
#define FDCAN_SFE_SFEC_MASK  PBL_GENMASK(29, 27)
#define FDCAN_SFE_SFT_MASK   PBL_GENMASK(31, 30)

/* Extended filter element, in two words */
#define FDCAN_EFE_EFID_MASK PBL_GENMASK(28, 0)
#define FDCAN_EFE_EFEC_MASK PBL_GENMASK(31, 29)
#define FDCAN_EFE_EFT_MASK  PBL_GENMASK(31, 30)

/* Filter element configuration: store in receive FIFO 0 */
#define FDCAN_FE_EC_FIFO0 1U
/* Filter type: classic, the first identifier the filter, the second the mask */
#define FDCAN_FE_T_CLASSIC 2U
