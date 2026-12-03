/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

/* Register offsets */

#define STM32_SYSCFG_EXTICR_OFFSET(line) (0x0008 + ((line) / 4U) * 4U)

/* Register fields of line n */

#define SYSCFG_EXTICR_MASK(line) (0xfU << (((line) % 4U) * 4U))
