/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: (GPL-2.0-only OR BSD-2-Clause) */

#ifndef _DT_BINDINGS_CLK_STMFX_H
#define _DT_BINDINGS_CLK_STMFX_H

/* STM32F4 RCC clocks other than gates, upstream binding values */
#define SYSTICK         0
#define FCLK            1
#define CLK_LSI         2
#define CLK_LSE         3
#define CLK_HSE_RTC     4
#define CLK_RTC         5
#define PLL_VCO_I2S     6
#define PLL_VCO_SAI     7
#define CLK_LCD         8
#define CLK_I2S         9
#define CLK_SAI1        10
#define CLK_SAI2        11
#define CLK_I2SQ_PDIV   12
#define CLK_SAIQ_PDIV   13
#define CLK_HSI         14
#define CLK_SYSCLK      15
#define END_PRIMARY_CLK 17

/* Clocks of this tree past the upstream ones */
#define CLK_HCLK    17
#define CLK_PCLK1   18
#define CLK_PCLK2   19
#define CLK_TIMCLK1 20
#define CLK_TIMCLK2 21
/* Main PLL: input divided by M, VCO, P and Q outputs */
#define CLK_VCO_IN 22
#define CLK_VCO    23
#define CLK_PLL_P  24
#define CLK_PLL_Q  25
/* Clock output 1, on its pin */
#define CLK_MCO1 26

#endif /* _DT_BINDINGS_CLK_STMFX_H */
