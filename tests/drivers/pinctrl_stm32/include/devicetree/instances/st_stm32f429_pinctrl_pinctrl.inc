/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

PBL_PINCTRL_STM32F4_DT_STATE(dt_usart1_pins,
                             PBL_PINCTRL_STM32_PINMUX(0x0908) | PBL_PINCTRL_STM32_SPEED(2),
                             PBL_PINCTRL_STM32_PINMUX(0x0a08) | PBL_PINCTRL_STM32_PULL_UP |
                                 PBL_PINCTRL_STM32_SPEED(2));
PBL_PINCTRL_STM32F4_DT_STATE(dt_i2c_pins, PBL_PINCTRL_STM32_PINMUX(0x6d05) |
                                              PBL_PINCTRL_STM32_OPEN_DRAIN |
                                              PBL_PINCTRL_STM32_NO_PULL);
PBL_PINCTRL_STM32F4_DT_STATE(dt_low_pins,
                             PBL_PINCTRL_STM32_PINMUX(0x0306) | PBL_PINCTRL_STM32_PULL_DOWN |
                                 PBL_PINCTRL_STM32_SPEED(1),
                             PBL_PINCTRL_STM32_PINMUX(0x0202) | PBL_PINCTRL_STM32_SPEED(3));
PBL_PINCTRL_STM32F4_DT_STATE(dt_adc_pins, PBL_PINCTRL_STM32_PINMUX(0x0411));
PBL_PINCTRL_STM32F4_DT_STATE(dt_gpio_pins, PBL_PINCTRL_STM32_PINMUX(0x0000));
PBL_PINCTRL_STM32F4_DT_STATE(dt_out_low_pins, PBL_PINCTRL_STM32_PINMUX(0x0100) |
                                                  PBL_PINCTRL_STM32F4_OUTPUT_LOW |
                                                  PBL_PINCTRL_STM32_PULL_DOWN |
                                                  PBL_PINCTRL_STM32_SPEED(1));
PBL_PINCTRL_STM32F4_DT_STATE(dt_out_high_pins, PBL_PINCTRL_STM32_PINMUX(0x6d00) |
                                                   PBL_PINCTRL_STM32F4_OUTPUT_HIGH |
                                                   PBL_PINCTRL_STM32_OPEN_DRAIN);
PBL_PINCTRL_STM32F4_DT_STATE(dt_mixed_pins,
                             PBL_PINCTRL_STM32_PINMUX(0x0100) | PBL_PINCTRL_STM32F4_OUTPUT_HIGH,
                             PBL_PINCTRL_STM32_PINMUX(0x0908));
