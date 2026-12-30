/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

MEMORY {
    ALLOY (rx) : ORIGIN = CONFIG_MODDABLE_XIP_BASE,
                 LENGTH = CONFIG_MODDABLE_XIP_SIZE
}
