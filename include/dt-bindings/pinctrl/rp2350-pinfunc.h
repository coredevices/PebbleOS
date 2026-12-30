/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: (GPL-2.0-only OR BSD-2-Clause) */

#ifndef _DT_BINDINGS_PINCTRL_RP2350_PINFUNC_H
#define _DT_BINDINGS_PINCTRL_RP2350_PINFUNC_H

#define RP2350_FUNC_HSTX            0
#define RP2350_FUNC_SPI             1
#define RP2350_FUNC_UART            2
#define RP2350_FUNC_I2C             3
#define RP2350_FUNC_PWM             4
#define RP2350_FUNC_SIO             5
#define RP2350_FUNC_PIO0            6
#define RP2350_FUNC_PIO1            7
#define RP2350_FUNC_PIO2            8
#define RP2350_FUNC_GPCK            9
#define RP2350_FUNC_XIP_CS1         9
#define RP2350_FUNC_CORESIGHT_TRACE 9
#define RP2350_FUNC_USB             10
#define RP2350_FUNC_UART_AUX        11
#define RP2350_FUNC_NULL            0x1f

#define RP2350_PINMUX(pin, func) (((pin) & 0x3f) | (((func) & 0x1f) << 8))

#endif /* _DT_BINDINGS_PINCTRL_RP2350_PINFUNC_H */
