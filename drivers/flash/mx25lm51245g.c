/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/flash/nor.h>

// Run in SPI mode: the octal modes take two-byte opcodes
PBL_FLASH_NOR_PART_DEFINE(pbl_flash_nor_mx25lm51245g) = {
  .name = "MX25LM51245G",
  .id = 0x3a85c2U,
  .flags = PBL_FLASH_NOR_F_4B_OPCODES | PBL_FLASH_NOR_F_SECR,
  .geometry =
      {
        .size = 64U * 1024U * 1024U,
        .page_size = 256U,
        .sector_size = 64U * 1024U,
        .subsector_size = 4U * 1024U,
        .sector_erase_ms = 220U,
        .subsector_erase_ms = 25U,
      },
  .qe = PBL_FLASH_NOR_QE_NONE,
  .sr1_bp_mask = 0x3CU,
  .power_up_us = 1500U,
  .reset_ms = 100U,
  .suspend_us = 60U,
  .resume_us = 100U,
  .dpd_enter_us = 10U,
  .dpd_exit_us = 35U,
};
