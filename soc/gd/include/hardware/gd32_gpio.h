/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

#define GD32_GPIO_PORT_SIZE 0x400U
#define GD32_GPIO_NUM_PINS  16U

#define GD32_GPIO_CTL_OFFSET(pin) ((pin) < 8U ? 0x0000U : 0x0004U)
#define GD32_GPIO_ISTAT_OFFSET    0x0008U
#define GD32_GPIO_OCTL_OFFSET     0x000cU
#define GD32_GPIO_BOP_OFFSET      0x0010U
#define GD32_GPIO_BC_OFFSET       0x0014U
#define GD32_GPIO_SPD_OFFSET      0x003cU

// Mode and configuration of a pin, MD in the low bits and CTL above
#define GPIO_CTL_SHIFT(pin) (4U * ((pin) % 8U))
#define GPIO_CTL_MASK(pin)  (0xfU << GPIO_CTL_SHIFT(pin))

#define GPIO_CTL_MD_INPUT     0x0U
#define GPIO_CTL_MD_OUT_10MHZ 0x1U
#define GPIO_CTL_MD_OUT_2MHZ  0x2U
#define GPIO_CTL_MD_OUT_50MHZ 0x3U

#define GPIO_CTL_IN_ANALOG   (0x0U << 2)
#define GPIO_CTL_IN_FLOATING (0x1U << 2)
#define GPIO_CTL_IN_PULL     (0x2U << 2)

#define GPIO_CTL_OUT_OD (0x1U << 2)
#define GPIO_CTL_OUT_AF (0x2U << 2)

#define GD32_AFIO_PCF0_OFFSET      0x0004U
#define GD32_AFIO_EXTISS_OFFSET(n) (0x0008U + 4U * ((n) / 4U))
#define GD32_AFIO_PCF1_OFFSET      0x001cU
#define GD32_AFIO_PCF_OFFSET(port) (0x003cU + 4U * (port))

// Reads back undefined: all ones leaves the debug port as it is
#define AFIO_PCF0_TIMER4CH3_IREMAP PBL_BIT(16)
#define AFIO_PCF0_SWJ_CFG_MASK     PBL_GENMASK(26, 24)
#define AFIO_PCF0_ENET_PHY_SEL     PBL_BIT(23)

#define AFIO_PCF1_EXMC_NADV PBL_BIT(10)

#define AFIO_PCF_AFCFG_MASK(pin) (0x3U << (2U * (pin)))

// Port a line of the EXTI serves
#define AFIO_EXTISS_MASK(n) (0xfU << (4U * ((n) % 4U)))
