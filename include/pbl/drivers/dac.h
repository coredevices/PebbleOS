/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_dac DAC
 * @ingroup drivers
 * @brief Digital-to-analog converters, set one channel at a time.
 *
 * A consumer takes a channel from the @c io-channels property of its node, as a
 * struct pbl_dac_channel, and sets its output in microvolts:
 *
 * @code{.c}
 * int ret = pbl_dac_write(&bias->channel, 1500000);
 * @endcode
 *
 * The output holds until the next write. Writes take the device lock and may sleep: they are for
 * threads, not interrupts.
 * @{
 */

struct pbl_dac;

/** @brief A channel of a DAC. */
struct pbl_dac_channel {
  /** DAC. */
  const struct pbl_dac *dac;
  /** Channel number. */
  uint32_t id;
};

/** @brief Initializer for a struct pbl_dac_channel. */
#define PBL_DAC_CHANNEL(_dac, _id) {.dac = (_dac), .id = (_id)}

/**
 * @brief Set the output of a channel.
 *
 * @param channel Channel.
 * @param microvolt Voltage to output, in microvolts, rounded to the nearest step.
 * @retval 0 Success.
 * @retval -ENODEV The DAC is not ready.
 * @retval -EINVAL No such channel.
 * @retval -ERANGE The DAC cannot output this voltage.
 * @return Another negative errno on an error of the DAC.
 */
int pbl_dac_write(const struct pbl_dac_channel *channel, int32_t microvolt);

/** @} */
