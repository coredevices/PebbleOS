/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

PBL_PINCTRL_STM32F4_DEFINE(pbl_pinctrl_stm32, "pinctrl", 0x40020000, PBL_HWSPINLOCK_NONE,
                           PBL_CLK(nullptr, 0), PBL_CLK(nullptr, 1), PBL_CLK(nullptr, 2),
                           PBL_CLK(nullptr, 3), PBL_CLK(nullptr, 4), PBL_CLK(nullptr, 5),
                           PBL_CLK(nullptr, 6), PBL_CLK(nullptr, 7), PBL_CLK(nullptr, 8),
                           PBL_CLK(nullptr, 9), PBL_CLK(nullptr, 10));
