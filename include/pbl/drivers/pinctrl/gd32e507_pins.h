/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

/**
 * @file
 * @brief GD32E507 pin functions, for @ref drivers_pinctrl_gd32_afio.
 */

#pragma once

/** @cond INTERNAL_HIDDEN */

/* PA0 */
#define GD32E507_PA0_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 0, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA0_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 0, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA0_WKUP0                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 0, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA0_USART1_CTS                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 0, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 3, 1, 0x1))
#define GD32E507_PA0_ADC01_IN0                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 0, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA0_TIMER1_CH0                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 0, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 8, 2, 0x5))
#define GD32E507_PA0_TIMER1_ETI                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 0, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 8, 2, 0x5))
#define GD32E507_PA0_TIMER4_CH0                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 0, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA0_TIMER7_ETI                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 0, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA0_ETH_MII_CRS                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 0, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PA1 */
#define GD32E507_PA1_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 1, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA1_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 1, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA1_USART1_RTS                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 3, 1, 0x1))
#define GD32E507_PA1_ADC01_IN1                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 1, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA1_TIMER4_CH1                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA1_TIMER1_CH1                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 8, 2, 0x5))
#define GD32E507_PA1_ETH_MII_RX_CLK                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 1, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 23, 1, 0x1))
#define GD32E507_PA1_ETH_RMII_REF_CLK                                                        \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 1, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 23, 1, 0x2))

/* PA2 */
#define GD32E507_PA2_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 2, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA2_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 2, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA2_CMP1_OUT                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 2, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA2_USART1_TX                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 2, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 3, 1, 0x1))
#define GD32E507_PA2_TIMER4_CH2                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 2, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA2_ADC01_IN2                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 2, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA2_TIMER8_CH0                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 2, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(1, 5, 1, 0x1))
#define GD32E507_PA2_TIMER1_CH2                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 2, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 8, 2, 0x3))
#define GD32E507_PA2_ETH_MII_MDIO                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 2, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA2_ETH_RMII_MDIO                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 2, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA2_SPI0_IO2                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 2, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 0, 1, 0x1))
#define GD32E507_PA2_WKUP3                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 2, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA2_CMP1_IM6                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 2, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PA3 */
#define GD32E507_PA3_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 3, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA3_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 3, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA3_USBHS_ULPI_D0                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 3, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA3_USART1_RX                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 3, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 3, 1, 0x1))
#define GD32E507_PA3_TIMER4_CH3                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 3, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA3_ADC01_IN3                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 3, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA3_TIMER1_CH3                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 3, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 8, 2, 0x3))
#define GD32E507_PA3_TIMER8_CH1                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 3, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(1, 5, 1, 0x1))
#define GD32E507_PA3_ETH_MII_COL                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 3, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA3_SPI0_IO3                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 3, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 0, 1, 0x1))

/* PA4 */
#define GD32E507_PA4_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 4, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA4_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 4, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA4_SPI0_NSS                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 4, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 0, 1, 0x1))
#define GD32E507_PA4_USART1_CK                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 4, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 3, 1, 0x1))
#define GD32E507_PA4_DAC_OUT0                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 4, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA4_ADC01_IN4                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 4, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA4_CMP1_IM4                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 4, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA4_CMP3_IM4                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 4, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA4_CMP5_IM4                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 4, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PA5 */
#define GD32E507_PA5_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 5, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA5_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 5, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA5_USBHS_ULPI_CK                                                           \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 5, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA5_SPI0_SCK                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 5, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 0, 1, 0x1))
#define GD32E507_PA5_ADC01_IN5                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 5, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA5_DAC_OUT1                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 5, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA5_CMP1_IM5                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 5, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA5_CMP3_IM5                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 5, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA5_CMP5_IM5                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 5, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PA6 */
#define GD32E507_PA6_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 6, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA6_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 6, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA6_SPI0_MISO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 6, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 0, 1, 0x1))
#define GD32E507_PA6_TIMER7_BRKIN                                                            \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 6, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA6_ADC01_IN6                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 6, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA6_TIMER2_CH0                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 6, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 10, 2, 0x1))
#define GD32E507_PA6_TIMER12_CH0                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 6, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(1, 8, 1, 0x1))

/* PA7 */
#define GD32E507_PA7_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 7, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA7_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 7, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA7_SPI0_MOSI                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 7, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 0, 1, 0x1))
#define GD32E507_PA7_TIMER7_CH0_ON                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 7, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA7_ADC01_IN7                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 7, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA7_TIMER2_CH1                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 7, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 10, 2, 0x1))
#define GD32E507_PA7_TIMER13_CH0                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 7, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(1, 9, 1, 0x1))
#define GD32E507_PA7_ETH_MII_RX_DV                                                           \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 7, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 21, 1, 0x1))
#define GD32E507_PA7_ETH_RMII_CRS_DV                                                         \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 7, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 21, 1, 0x1))
#define GD32E507_PA7_CMP1_IP                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 7, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PA8 */
#define GD32E507_PA8_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 8, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA8_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 8, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA8_SHRTIMER_ST0CH0                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA8_I2C2_SCL                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA8_USART0_CK                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA8_TIMER0_CH0                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 6, 2, 0x3))
#define GD32E507_PA8_CK_OUT                                                                      \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA8_USBHS_SOF                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA8_CTC_SYNC                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(1, 11, 2, 0x1))

/* PA9 */
#define GD32E507_PA9_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 9, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA9_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 9, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA9_CAN2_RX                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 9, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA9_SHRTIMER_ST0CH1                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 3, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA9_I2C2_SMBA                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA9_USART0_TX                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 2, 1, 0x1))
#define GD32E507_PA9_TIMER0_CH1                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 6, 2, 0x3))
#define GD32E507_PA9_USBHS_VBUS                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 9, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PA10 */
#define GD32E507_PA10_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 10, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA10_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 10, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA10_CAN2_TX                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA10_CMP5_OUT                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA10_SHRTIMER_ST1CH0                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 3, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA10_USART0_RX                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 10, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 2, 1, 0x1))
#define GD32E507_PA10_TIMER0_CH2                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 6, 2, 0x3))
#define GD32E507_PA10_USBHS_ID                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PA11 */
#define GD32E507_PA11_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 11, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA11_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 11, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA11_SHRTIMER_ST1CH1                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 11, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA11_USART5_TX                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 11, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA11_USART0_CTS                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 11, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA11_CAN0_RX                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 11, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 13, 2, 0x1))
#define GD32E507_PA11_TIMER0_CH3                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 11, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 6, 2, 0x3))
#define GD32E507_PA11_USBHS_DM                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 11, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PA12 */
#define GD32E507_PA12_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 12, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA12_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 12, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA12_CMP1_OUT                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA12_SHRTIMER_FLT0                                                           \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 12, PBL_PINCTRL_GD32_AFIO_INPUT, 3, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA12_USART5_RX                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 12, PBL_PINCTRL_GD32_AFIO_INPUT, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA12_USART0_RTS                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA12_CAN0_TX                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 13, 2, 0x1))
#define GD32E507_PA12_TIMER0_ETI                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 12, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 6, 2, 0x3))
#define GD32E507_PA12_USBHS_DP                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PA13 */
#define GD32E507_PA13_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 13, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA13_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 13, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PA14 */
#define GD32E507_PA14_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 14, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA14_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 14, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PA15 */
#define GD32E507_PA15_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 15, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA15_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 15, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA15_SHRTIMER_FLT1                                                           \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 15, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PA15_SPI2_NSS                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 15, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 28, 1, 0x1))
#define GD32E507_PA15_I2S2_WS                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_A, 15, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 28, 1, 0x1))

/* PB0 */
#define GD32E507_PB0_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 0, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB0_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 0, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB0_USBHS_ULPI_D1                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 0, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB0_ADC01_IN8                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 0, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB0_TIMER2_CH2                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 0, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 10, 2, 0x5))
#define GD32E507_PB0_TIMER7_CH1_ON                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 0, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB0_ETH_MII_RXD2                                                            \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 0, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 21, 1, 0x1))
#define GD32E507_PB0_CMP3_IP                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 0, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PB1 */
#define GD32E507_PB1_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 1, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB1_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 1, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB1_CMP3_OUT                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB1_USBHS_ULPI_D2                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB1_SHRTIMER_SCOUT                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 3, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB1_ADC01_IN9                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 1, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB1_TIMER2_CH3                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 10, 2, 0x5))
#define GD32E507_PB1_TIMER7_CH2_ON                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB1_ETH_MII_RXD3                                                            \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 1, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 21, 1, 0x1))

/* PB2 */
#define GD32E507_PB2_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 2, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB2_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 2, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB2_USBHS_ULPI_D4                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 2, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB2_SHRTIMER_SCIN                                                           \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 2, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB2_CMP3_IM7                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 2, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PB3 */
#define GD32E507_PB3_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 3, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB3_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 3, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB3_SHRTIMER_SCOUT                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 3, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB3_SHRTIMER_EXEV8                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 3, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB3_SPI2_SCK                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 3, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 28, 1, 0x1))
#define GD32E507_PB3_I2S2_CK                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 3, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 28, 1, 0x1))

/* PB4 */
#define GD32E507_PB4_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 4, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB4_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 4, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB4_SHRTIMER_EXEV6                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 4, PBL_PINCTRL_GD32_AFIO_INPUT, 3, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB4_I2C2_SDA                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 4, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB4_I2S2_ADD_SD                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 4, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB4_SPI2_MISO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 4, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 28, 1, 0x1))
#define GD32E507_PB4_I2C0_TXFRAME                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 4, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PB5 */
#define GD32E507_PB5_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 5, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB5_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 5, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB5_USBHS_ULPI_D7                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 5, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB5_SHRTIMER_EXEV5                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 5, PBL_PINCTRL_GD32_AFIO_INPUT, 3, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB5_I2C2_SCL                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 5, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB5_I2C0_SMBA                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 5, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB5_SPI2_MOSI                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 5, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 28, 1, 0x1))
#define GD32E507_PB5_I2S2_SD                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 5, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 28, 1, 0x1))
#define GD32E507_PB5_ETH_MII_PPS_OUT                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 5, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB5_ETH_RMII_PPS_OUT                                                            \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 5, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB5_WKUP5                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 5, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PB6 */
#define GD32E507_PB6_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 6, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB6_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 6, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB6_SHRTIMER_SCIN                                                           \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 6, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB6_SHRTIMER_EXEV3                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 6, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB6_I2C0_SCL                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 6, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 1, 1, 0x1))
#define GD32E507_PB6_TIMER3_CH0                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 6, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 12, 1, 0x1))

/* PB7 */
#define GD32E507_PB7_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 7, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB7_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 7, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB7_SHRTIMER_EXEV2                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 7, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB7_I2C0_SDA                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(                                               \
      PBL_PINCTRL_GD32_AFIO_PORT_B, 7, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
      PBL_PINCTRL_GD32_AFIO_REMAP(0, 1, 1, 0x1) | PBL_PINCTRL_GD32_AFIO_NADV_OFF)
#define GD32E507_PB7_TIMER3_CH1                                            \
  PBL_PINCTRL_GD32_AFIO_PIN(                                               \
      PBL_PINCTRL_GD32_AFIO_PORT_B, 7, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
      PBL_PINCTRL_GD32_AFIO_REMAP(0, 12, 1, 0x1) | PBL_PINCTRL_GD32_AFIO_NADV_OFF)
#define GD32E507_PB7_EXMC_NADV                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 7, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(1, 10, 1, 0x1))

/* PB8 */
#define GD32E507_PB8_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 8, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB8_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 8, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB8_SHRTIMER_EXEV7                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 8, PBL_PINCTRL_GD32_AFIO_INPUT, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB8_I2C2_SDA                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB8_TIMER3_CH2                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 12, 1, 0x1))
#define GD32E507_PB8_TIMER9_CH0                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(1, 6, 1, 0x1))
#define GD32E507_PB8_ETH_MII_TXD3                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB8_CAN0_RX                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 8, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 13, 2, 0x4))

/* PB9 */
#define GD32E507_PB9_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 9, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB9_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 9, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB9_CMP1_OUT                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB9_SHRTIMER_EXEV4                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 9, PBL_PINCTRL_GD32_AFIO_INPUT, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB9_TIMER3_CH3                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB9_TIMER10_CH0                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(1, 7, 1, 0x1))
#define GD32E507_PB9_CAN0_TX                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 13, 2, 0x4))

/* PB10 */
#define GD32E507_PB10_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 10, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB10_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 10, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB10_CAN2_RX                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 10, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB10_USBHS_ULPI_D3                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB10_SHRTIMER_FLT2                                                           \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 10, PBL_PINCTRL_GD32_AFIO_INPUT, 3, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB10_I2C1_SCL                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB10_USART2_TX                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 4, 2, 0x1))
#define GD32E507_PB10_ETH_MII_RX_ER                                                           \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 10, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PB11 */
#define GD32E507_PB11_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 11, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB11_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 11, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB11_CAN2_TX                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 11, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB11_USBHS_ULPI_D4                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 11, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB11_SHRTIMER_FLT3                                                           \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 11, PBL_PINCTRL_GD32_AFIO_INPUT, 3, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB11_I2C1_SDA                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 11, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB11_USART2_RX                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 11, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 4, 2, 0x1))
#define GD32E507_PB11_ETH_MII_TX_EN                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 11, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB11_ETH_RMII_TX_EN                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 11, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB11_CMP5_IP                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 11, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PB12 */
#define GD32E507_PB12_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 12, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB12_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 12, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB12_USBHS_ULPI_D5                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB12_SHRTIMER_ST2CH0                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB12_SPI1_NSS                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB12_I2S1_WS                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB12_I2C1_SMBA                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB12_USART2_CK                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 4, 2, 0x1))
#define GD32E507_PB12_TIMER0_BRKIN                                                            \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 12, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB12_CAN1_RX                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 12, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 22, 1, 0x1))
#define GD32E507_PB12_ETH_MII_TXD0                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB12_ETH_RMII_TXD0                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PB13 */
#define GD32E507_PB13_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 13, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB13_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 13, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB13_USBHS_ULPI_D6                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 13, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB13_SHRTIMER_ST2CH1                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 13, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB13_SPI1_SCK                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 13, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB13_I2S1_CK                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 13, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB13_USART2_CTS                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 13, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 4, 2, 0x3))
#define GD32E507_PB13_TIMER0_CH0_ON                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 13, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 6, 2, 0x1))
#define GD32E507_PB13_CAN1_TX                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 13, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 22, 1, 0x1))
#define GD32E507_PB13_ETH_MII_TXD1                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 13, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB13_ETH_RMII_TXD1                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 13, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB13_I2C1_TXFRAME                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 13, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PB14 */
#define GD32E507_PB14_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 14, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB14_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 14, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB14_SHRTIMER_ST3CH0                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 14, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB14_I2S1_ADD_SD                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 14, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB14_SPI1_MISO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 14, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB14_USART2_RTS                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 14, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 4, 2, 0x3))
#define GD32E507_PB14_TIMER0_CH1_ON                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 14, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 6, 2, 0x1))
#define GD32E507_PB14_TIMER11_CH0                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 14, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PB15 */
#define GD32E507_PB15_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 15, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB15_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 15, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB15_SHRTIMER_ST3CH1                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 15, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB15_SPI1_MOSI                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 15, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB15_TIMER0_CH2_ON                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 15, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 6, 2, 0x1))
#define GD32E507_PB15_I2S1_SD                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 15, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB15_TIMER11_CH1                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 15, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB15_WKUP6                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 15, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PB15_CMP5_IM7                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_B, 15, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PC0 */
#define GD32E507_PC0_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 0, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC0_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 0, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC0_USBHS_ULPI_STP                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 0, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC0_ADC01_IN10                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 0, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PC1 */
#define GD32E507_PC1_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 1, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC1_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 1, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC1_ADC01_IN11                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 1, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC1_ETH_MII_MDC                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC1_ETH_RMII_MDC                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PC2 */
#define GD32E507_PC2_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 2, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC2_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 2, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC2_USBHS_ULPI_DIR                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 2, PBL_PINCTRL_GD32_AFIO_INPUT, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC2_I2S1_ADD_SD                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 2, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC2_ADC01_IN12                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 2, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC2_ETH_MII_TXD2                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 2, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PC3 */
#define GD32E507_PC3_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 3, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC3_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 3, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC3_USBHS_ULPI_NXT                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 3, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC3_ADC01_IN13                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 3, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC3_ETH_MII_TX_CLK                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 3, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PC4 */
#define GD32E507_PC4_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 4, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC4_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 4, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC4_ADC01_IN14                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 4, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC4_ETH_MII_RXD0                                                            \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 4, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 21, 1, 0x1))
#define GD32E507_PC4_ETH_RMII_RXD0                                                           \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 4, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 21, 1, 0x1))

/* PC5 */
#define GD32E507_PC5_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 5, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC5_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 5, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC5_ADC01_IN15                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 5, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC5_ETH_MII_RXD1                                                            \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 5, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 21, 1, 0x1))
#define GD32E507_PC5_ETH_RMII_RXD1                                                           \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 5, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 21, 1, 0x1))

/* PC6 */
#define GD32E507_PC6_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 6, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC6_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 6, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC6_SHRTIMER_EXEV9                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 6, PBL_PINCTRL_GD32_AFIO_INPUT, 3, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC6_CMP5_OUT                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 6, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC6_USART5_TX                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 6, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC6_I2S1_MCK                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 6, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC6_TIMER7_CH0                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 6, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PC7 */
#define GD32E507_PC7_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 7, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC7_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 7, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC7_SHRTIMER_FLT4                                                           \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 7, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC7_USART5_RX                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 7, PBL_PINCTRL_GD32_AFIO_INPUT, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC7_I2S2_MCK                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 7, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC7_TIMER7_CH1                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 7, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PC8 */
#define GD32E507_PC8_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 8, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC8_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 8, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC8_SHRTIMER_ST4CH0                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC8_USART5_CK                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC8_TIMER7_CH2                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PC9 */
#define GD32E507_PC9_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 9, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC9_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 9, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC9_SHRTIMER_ST4CH1                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC9_I2C2_SDA                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC9_TIMER7_CH3                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PC10 */
#define GD32E507_PC10_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 10, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC10_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 10, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC10_I2C2_SCL                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC10_UART3_TX                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PC11 */
#define GD32E507_PC11_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 11, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC11_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 11, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC11_SHRTIMER_EXEV1                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 11, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC11_I2S2_ADD_SD                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 11, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC11_UART3_RX                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 11, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PC12 */
#define GD32E507_PC12_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 12, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC12_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 12, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC12_SHRTIMER_EXEV0                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 12, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC12_UART4_TX                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PC13 */
#define GD32E507_PC13_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 13, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC13_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 13, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC13_TAMPER_RTC                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 13, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC13_WKUP1                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 13, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PC14 */
#define GD32E507_PC14_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 14, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC14_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 14, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC14_OSC32IN                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 14, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PC15 */
#define GD32E507_PC15_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 15, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC15_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 15, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PC15_OSC32OUT                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_C, 15, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PD0 */
#define GD32E507_PD0_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 0, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD0_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 0, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD0_EXMC_D2                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 0, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD0_CAN0_RX                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 0, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 13, 2, 0x8))

/* PD1 */
#define GD32E507_PD1_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 1, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD1_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 1, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD1_EXMC_D3                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD1_CAN0_TX                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_REMAP(0, 13, 2, 0x8))

/* PD2 */
#define GD32E507_PD2_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 2, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD2_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 2, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD2_TIMER2_ETI                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 2, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD2_UART4_RX                                                                \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 2, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PD3 */
#define GD32E507_PD3_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 3, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD3_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 3, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD3_EXMC_CLK                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 3, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PD4 */
#define GD32E507_PD4_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 4, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD4_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 4, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD4_SHRTIMER_FLT2                                                           \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 4, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD4_EXMC_NOE                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 4, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PD5 */
#define GD32E507_PD5_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 5, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD5_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 5, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD5_SHRTIMER_EXEV2                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 5, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD5_EXMC_NWE                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 5, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PD6 */
#define GD32E507_PD6_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 6, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD6_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 6, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD6_EXMC_NWAIT                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 6, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PD7 */
#define GD32E507_PD7_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 7, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD7_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 7, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD7_EXMC_NE0                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 7, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD7_EXMC_NCE1                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 7, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PD8 */
#define GD32E507_PD8_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 8, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD8_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 8, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD8_EXMC_D13                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PD9 */
#define GD32E507_PD9_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 9, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD9_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 9, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD9_EXMC_D14                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PD10 */
#define GD32E507_PD10_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 10, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD10_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 10, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD10_EXMC_D15                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PD11 */
#define GD32E507_PD11_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 11, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD11_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 11, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD11_EXMC_A16                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 11, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PD12 */
#define GD32E507_PD12_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 12, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD12_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 12, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD12_EXMC_A17                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PD13 */
#define GD32E507_PD13_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 13, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD13_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 13, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD13_EXMC_A18                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 13, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PD14 */
#define GD32E507_PD14_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 14, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD14_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 14, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD14_EXMC_D0                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 14, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PD15 */
#define GD32E507_PD15_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 15, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD15_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 15, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PD15_EXMC_D1                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_D, 15, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE0 */
#define GD32E507_PE0_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 0, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE0_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 0, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE0_CAN2_RX                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 0, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE0_SHRTIMER_SCIN                                                           \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 0, PBL_PINCTRL_GD32_AFIO_INPUT, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE0_TIMER3_ETI                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 0, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE0_EXMC_NBL0                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 0, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE1 */
#define GD32E507_PE1_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 1, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE1_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 1, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE1_CAN2_TX                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE1_SHRTIMER_SCOUT                                                              \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE1_EXMC_NBL1                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE2 */
#define GD32E507_PE2_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 2, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE2_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 2, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE2_EXMC_A23                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 2, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE3 */
#define GD32E507_PE3_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 3, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE3_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 3, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE3_EXMC_A19                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 3, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE4 */
#define GD32E507_PE4_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 4, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE4_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 4, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE4_EXMC_A20                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 4, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE5 */
#define GD32E507_PE5_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 5, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE5_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 5, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE5_EXMC_A21                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 5, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE6 */
#define GD32E507_PE6_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 6, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE6_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 6, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE6_EXMC_A22                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 6, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE6_WKUP2                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 6, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE7 */
#define GD32E507_PE7_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 7, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE7_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 7, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE7_EXMC_D4                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 7, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE8 */
#define GD32E507_PE8_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 8, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE8_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 8, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE8_CMP1_OUT                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE8_EXMC_D5                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE9 */
#define GD32E507_PE9_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 9, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE9_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 9, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE9_CMP3_OUT                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE9_EXMC_D6                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE10 */
#define GD32E507_PE10_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 10, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE10_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 10, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE10_CMP5_OUT                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE10_EXMC_D7                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE11 */
#define GD32E507_PE11_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 11, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE11_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 11, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE11_CMP5_OUT                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 11, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE11_EXMC_D8                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 11, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE12 */
#define GD32E507_PE12_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 12, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE12_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 12, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE12_CMP3_OUT                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE12_EXMC_D9                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE13 */
#define GD32E507_PE13_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 13, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE13_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 13, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE13_CMP1_OUT                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 13, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE13_EXMC_D10                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 13, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE14 */
#define GD32E507_PE14_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 14, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE14_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 14, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE14_EXMC_D11                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 14, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PE15 */
#define GD32E507_PE15_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 15, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE15_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 15, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PE15_EXMC_D12                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_E, 15, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF0 */
#define GD32E507_PF0_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 0, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF0_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 0, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF0_EXMC_A0                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 0, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF0_SQPI_D0                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 0, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF1 */
#define GD32E507_PF1_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 1, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF1_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 1, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF1_EXMC_A1                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF2 */
#define GD32E507_PF2_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 2, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF2_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 2, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF2_EXMC_A2                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 2, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF2_SQPI_D2                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 2, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF3 */
#define GD32E507_PF3_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 3, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF3_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 3, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF3_EXMC_A3                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 3, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF4 */
#define GD32E507_PF4_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 4, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF4_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 4, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF4_EXMC_A4                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 4, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF4_SQPI_D1                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 4, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF5 */
#define GD32E507_PF5_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 5, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF5_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 5, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF5_EXMC_A5                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 5, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF6 */
#define GD32E507_PF6_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 6, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF6_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 6, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF6_EXMC_NIORD                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 6, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF6_SQPI_CSN                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 6, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF7 */
#define GD32E507_PF7_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 7, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF7_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 7, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF7_EXMC_NREG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 7, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF8 */
#define GD32E507_PF8_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 8, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF8_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 8, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF8_EXMC_NIOWR                                                                  \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF8_WKUP7                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 8, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF8_SQPI_CLK                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF9 */
#define GD32E507_PF9_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 9, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF9_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 9, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF9_EXMC_CD                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 9, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF10 */
#define GD32E507_PF10_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 10, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF10_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 10, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF10_EXMC_INTR                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 10, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF10_SQPI_D3                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF11 */
#define GD32E507_PF11_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 11, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF11_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 11, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF11_EXMC_NIOS16                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 11, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF12 */
#define GD32E507_PF12_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 12, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF12_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 12, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF12_EXMC_A6                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF13 */
#define GD32E507_PF13_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 13, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF13_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 13, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF13_EXMC_A7                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 13, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF14 */
#define GD32E507_PF14_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 14, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF14_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 14, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF14_EXMC_A8                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 14, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PF15 */
#define GD32E507_PF15_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 15, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF15_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 15, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PF15_EXMC_A9                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_F, 15, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG0 */
#define GD32E507_PG0_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 0, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG0_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 0, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG0_EXMC_A10                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 0, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG1 */
#define GD32E507_PG1_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 1, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG1_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 1, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG1_EXMC_A11                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 1, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG2 */
#define GD32E507_PG2_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 2, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG2_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 2, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG2_EXMC_A12                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 2, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG3 */
#define GD32E507_PG3_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 3, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG3_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 3, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG3_EXMC_A13                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 3, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG4 */
#define GD32E507_PG4_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 4, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG4_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 4, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG4_EXMC_A14                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 4, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG4_SQPI_CSN                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 4, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG5 */
#define GD32E507_PG5_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 5, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG5_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 5, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG5_EXMC_A15                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 5, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG6 */
#define GD32E507_PG6_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 6, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG6_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 6, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG6_SHRTIMER_ST4CH0                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 6, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG6_EXMC_INT1                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 6, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG6_SQPI_D1                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 6, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG7 */
#define GD32E507_PG7_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 7, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG7_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 7, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG7_SHRTIMER_ST4CH1                                                             \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 7, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 2, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG7_USART5_CK                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 7, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG7_EXMC_INT2                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 7, PBL_PINCTRL_GD32_AFIO_INPUT, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG8 */
#define GD32E507_PG8_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 8, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG8_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 8, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG8_SQPI_D2                                                                     \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 8, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG9 */
#define GD32E507_PG9_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 9, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG9_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 9, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG9_USART5_RX                                                               \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 9, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG9_EXMC_NE1                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG9_EXMC_NCE2                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 9, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG10 */
#define GD32E507_PG10_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 10, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG10_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 10, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG10_SHRTIMER_FLT4                                                           \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 10, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG10_EXMC_NCE3_0                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG10_EXMC_NE2                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 10, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG11 */
#define GD32E507_PG11_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 11, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG11_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 11, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG11_SHRTIMER_EXEV3                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 11, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG11_EXMC_NCE3_1                                                                 \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 11, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG12 */
#define GD32E507_PG12_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 12, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG12_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 12, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG12_SHRTIMER_EXEV4                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 12, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG12_EXMC_NE3                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 12, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG13 */
#define GD32E507_PG13_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 13, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG13_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 13, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG13_SHRTIMER_EXEV9                                                          \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 13, PBL_PINCTRL_GD32_AFIO_INPUT, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG13_EXMC_A24                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 13, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG14 */
#define GD32E507_PG14_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 14, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG14_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 14, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG14_USART5_TX                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 14, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 1, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG14_EXMC_A25                                                                    \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 14, PBL_PINCTRL_GD32_AFIO_ALTERNATE, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)

/* PG15 */
#define GD32E507_PG15_GPIO                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 15, PBL_PINCTRL_GD32_AFIO_GPIO, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
#define GD32E507_PG15_ANALOG                                                                   \
  PBL_PINCTRL_GD32_AFIO_PIN(PBL_PINCTRL_GD32_AFIO_PORT_G, 15, PBL_PINCTRL_GD32_AFIO_ANALOG, 0, \
                            PBL_PINCTRL_GD32_AFIO_NO_REMAP)
/** @endcond */
