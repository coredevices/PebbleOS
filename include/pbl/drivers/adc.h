/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_adc ADC
 * @ingroup drivers
 * @brief Analog-to-digital converters, read one channel at a time.
 *
 * A consumer takes a channel from the @c io-channels property of its node, as a
 * struct pbl_adc_channel, and reads it in microvolts:
 *
 * @code{.c}
 * int32_t uv;
 * int ret = pbl_adc_read(&keys->channel, &uv);
 * @endcode
 *
 * Reads take the device lock and may sleep: they are for threads, not interrupts.
 * @{
 */

struct pbl_adc;

/** @brief A channel of an ADC. */
struct pbl_adc_channel {
  /** ADC. */
  const struct pbl_adc *adc;
  /** Channel number. */
  uint32_t id;
};

/** @brief Initializer for a struct pbl_adc_channel. */
#define PBL_ADC_CHANNEL(_adc, _id) {.adc = (_adc), .id = (_id)}

/**
 * @brief Convert a channel once.
 *
 * @param channel Channel.
 * @param[out] microvolt Voltage at the input, in microvolts.
 * @retval 0 Success.
 * @retval -ENODEV The ADC is not ready.
 * @retval -EINVAL No such channel.
 * @return Another negative errno on a conversion error.
 */
int pbl_adc_read(const struct pbl_adc_channel *channel, int32_t *microvolt);

/** @} */
