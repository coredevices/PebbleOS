/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

/**
 * @defgroup soc_nrf_psel Pin select
 * @ingroup soc_nrf
 * @brief The values nRF peripherals take to route a signal to a pin.
 * @{
 */

/** @brief Pin select value of pin @p _pin of port @p _port. */
#define PBL_SOC_NRF_PSEL(_port, _pin) (((uint32_t)(_port) << 5) | (uint32_t)(_pin))

/** @brief Pin select value of a signal left disconnected. */
#define PBL_SOC_NRF_PSEL_DISCONNECTED 0xFFFFFFFFU

/** @} */
