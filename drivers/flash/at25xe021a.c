/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/flash/nor.h>

// Also the AT25DF021A, which answers with the same ID and erases no slower
PBL_FLASH_NOR_PART_DEFINE(pbl_flash_nor_at25xe021a) = {
  .name = "AT25XE021A",
  .id = 0x01431fU,
  .flags = PBL_FLASH_NOR_F_GLOBAL_UNPROTECT,
  .geometry =
      {
        .size = 256U * 1024U,
        .page_size = 256U,
        .sector_size = 64U * 1024U,
        .subsector_size = 4U * 1024U,
        .sector_erase_ms = 720U,
        .subsector_erase_ms = 45U,
      },
  // Software protection status
  .sr1_bp_mask = 0x0CU,
  .power_up_us = 3000U,
  .dpd_enter_us = 3U,
  .dpd_exit_us = 8U,
};
