/*
 * SPDX-FileCopyrightText: 2026 Google LLC
 * SPDX-License-Identifier: Apache-2.0
 */

    /* RP2350 bootrom IMAGE_DEF metadata block; must lie within the first 4 KiB of flash. */
    .rp2350.image_def : ALIGN(4) {
        KEEP(*(.rp2350.image_def))
    } >FLASH
