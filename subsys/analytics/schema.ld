/*
 * SPDX-FileCopyrightText: 2026 Core Devices LLC
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Record version, then metric names and types in record order, for the
 * record parsers.
 * Never loaded.
 */
SECTIONS
{
    .analytics_schema 0 (INFO) : {
        KEEP(*(.analytics_schema_version))
        KEEP(*(SORT_BY_NAME(.analytics_schema.*)))
    }
}
