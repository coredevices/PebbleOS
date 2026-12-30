/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/flash/nor.h>

PBL_FLASH_NOR_PART_DEFINE(pbl_flash_nor_gd25q16e) = {
  .name = "GD25Q16E",
  .id = 0x1540c8U,
  .geometry =
      {
        .size = 2U * 1024U * 1024U,
        .page_size = 256U,
        .sector_size = 64U * 1024U,
        .subsector_size = 4U * 1024U,
        .sector_erase_ms = 250U,
        .subsector_erase_ms = 45U,
      },
  // Security registers 0 and 1, locked by LB0 and LB1 (status register 2 bits 2 and 3)
  .otp = PBL_FLASH_NOR_OTP(1024U, 2U, 0x0000U, 0x1000U, 2U),
  .qe = PBL_FLASH_NOR_QE_SR2_BIT1,
  .sr1_bp_mask = 0x7CU,
  .power_up_us = 1000U,
  .reset_ms = 12U,
  .suspend_us = 20U,
  .resume_us = 100U,
  .dpd_enter_us = 3U,
  .dpd_exit_us = 20U,
};
