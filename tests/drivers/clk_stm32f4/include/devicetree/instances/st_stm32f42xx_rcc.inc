/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

PBL_CLK_STM32F4_DEFINE(dt_rcc, "rcc", 0x40023800, 0x40007000,
                       PBL_CLK_ASSIGNED(PBL_CLK(&dt_rcc, STM32F4_CLK_ID(1, 22)),
                                        PBL_CLK(&dt_rcc, STM32F4_CLK_ID(1, 14)), 1000000),
                       PBL_CLK_ASSIGNED(PBL_CLK(&dt_rcc, STM32F4_CLK_ID(1, 23)), {}, 192000000),
                       PBL_CLK_ASSIGNED(PBL_CLK(&dt_rcc, STM32F4_CLK_ID(1, 25)), {}, 48000000),
                       PBL_CLK_ASSIGNED(PBL_CLK(&dt_rcc, STM32F4_CLK_ID(1, 15)),
                                        PBL_CLK(&dt_rcc, STM32F4_CLK_ID(1, 24)), 0),
                       PBL_CLK_ASSIGNED(PBL_CLK(&dt_rcc, STM32F4_CLK_ID(1, 24)), {}, 96000000),
                       PBL_CLK_ASSIGNED(PBL_CLK(&dt_rcc, STM32F4_CLK_ID(1, 17)), {}, 96000000),
                       PBL_CLK_ASSIGNED(PBL_CLK(&dt_rcc, STM32F4_CLK_ID(1, 18)), {}, 24000000),
                       PBL_CLK_ASSIGNED(PBL_CLK(&dt_rcc, STM32F4_CLK_ID(1, 19)), {}, 48000000),
                       PBL_CLK_ASSIGNED(PBL_CLK(&dt_rcc, STM32F4_CLK_ID(1, 6)), {}, 256000000),
                       PBL_CLK_ASSIGNED(PBL_CLK(&dt_rcc, STM32F4_CLK_ID(1, 9)),
                                        PBL_CLK(&dt_rcc, STM32F4_CLK_ID(1, 6)), 51200000));
