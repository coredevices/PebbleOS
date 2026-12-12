/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/kernel/compiler.h>

#define PICOBIN_BLOCK_MARKER_START 0xffffded3U
#define PICOBIN_BLOCK_MARKER_END   0xab123579U

#define PICOBIN_ITEM_IMAGE_TYPE 0x42U
#define PICOBIN_ITEM_LAST       0xffU

#define PICOBIN_IMAGE_TYPE_EXE        (0x1U << 0)
#define PICOBIN_IMAGE_TYPE_SEC_SECURE (0x2U << 4)
#define PICOBIN_IMAGE_TYPE_CPU_ARM    (0x0U << 8)
#define PICOBIN_IMAGE_TYPE_RP2350     (0x1U << 12)

#define PICOBIN_IMAGE_TYPE_WORD                                                            \
  (((PICOBIN_IMAGE_TYPE_EXE | PICOBIN_IMAGE_TYPE_SEC_SECURE | PICOBIN_IMAGE_TYPE_CPU_ARM | \
     PICOBIN_IMAGE_TYPE_RP2350)                                                            \
    << 16) |                                                                               \
   (0x01U << 8) | PICOBIN_ITEM_IMAGE_TYPE)

#define PICOBIN_LAST_WORD ((0x0001U << 8) | PICOBIN_ITEM_LAST)

// RP2350 bootrom requires an IMAGE_DEF block within the first 4 KiB of flash
PBL_USED PBL_EXTERNALLY_VISIBLE
    PBL_SECTION(".rp2350.image_def") const uint32_t pbl_rp2350_image_def[] = {
      PICOBIN_BLOCK_MARKER_START, PICOBIN_IMAGE_TYPE_WORD, PICOBIN_LAST_WORD, 0x00000000U,
      PICOBIN_BLOCK_MARKER_END,
};
