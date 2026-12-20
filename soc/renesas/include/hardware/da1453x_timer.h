/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define DA1453X_TIMER0_CTRL_OFFSET     0x00U
#define DA1453X_TIMER0_ON_OFFSET       0x02U
#define DA1453X_TIMER0_RELOAD_M_OFFSET 0x04U
#define DA1453X_TIMER0_RELOAD_N_OFFSET 0x06U

#define TIMER0_CTRL_TIM0_CTRL    PBL_BIT(0)
#define TIMER0_CTRL_TIM0_CLK_SEL PBL_BIT(1)
// Set, it divides the on-counter clock by 10: the reverse of what the datasheet tells
#define TIMER0_CTRL_TIM0_CLK_DIV PBL_BIT(2)

#define DA1453X_TIMER1_CTRL_OFFSET      0x00U
#define DA1453X_TIMER1_STATUS_OFFSET    0x08U
#define DA1453X_TIMER1_CLR_EVENT_OFFSET 0x14U

#define TIMER1_CTRL_RELOAD_MASK  PBL_GENMASK(10, 0)
#define TIMER1_CTRL_ENABLE       PBL_BIT(11)
#define TIMER1_CTRL_COUNT_DOWN   PBL_BIT(12)
#define TIMER1_CTRL_IRQ_EN       PBL_BIT(13)
#define TIMER1_CTRL_FREE_RUN     PBL_BIT(14)
#define TIMER1_CTRL_USE_SYS_CLK  PBL_BIT(15)
#define TIMER1_CTRL_CLK_EN       PBL_BIT(16)
#define TIMER1_STATUS_VALUE_MASK PBL_GENMASK(10, 0)
