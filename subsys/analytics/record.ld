/*
 * SPDX-FileCopyrightText: 2026 Core Devices LLC
 * SPDX-License-Identifier: Apache-2.0
 */

        /* Heartbeat record, as long as the bytes the metrics reserve */
        . = ALIGN(4);
        __analytics_rec_start = .;
        KEEP(*(.analytics_rec.*))
        __analytics_rec_end = .;
