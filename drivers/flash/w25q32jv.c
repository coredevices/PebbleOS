/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/flash/nor.h>

PBL_FLASH_NOR_PART_DEFINE(pbl_flash_nor_w25q32jv) = {
  .name = "W25Q32JV",
  .id = 0x1640efU,
  .geometry =
      {
        .size = 4U * 1024U * 1024U,
        .page_size = 256U,
        .sector_size = 64U * 1024U,
        .subsector_size = 4U * 1024U,
        .sector_erase_ms = 150U,
        .subsector_erase_ms = 45U,
      },
  // Security registers 1 to 3, locked by LB1 to LB3 (status register 2 bits 3 to 5)
  .otp = PBL_FLASH_NOR_OTP(256U, 3U, 0x1000U, 0x1000U, 3U),
  .qe = PBL_FLASH_NOR_QE_SR2_BIT1,
  .sr1_bp_mask = 0x7CU,
  .power_up_us = 5000U,
  .reset_ms = 1U,
  .suspend_us = 20U,
  .resume_us = 100U,
  .dpd_enter_us = 3U,
  .dpd_exit_us = 3U,
};
