/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/adc.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_adc_driver ADC drivers
 * @ingroup drivers_adc
 * @brief Interface for ADC drivers.
 *
 * A driver embeds a struct pbl_adc in its instance, sets it up with PBL_ADC_STATE_DEFINE() and
 * PBL_ADC_INIT(), and implements the struct pbl_adc_ops the class calls.
 * @{
 */

/** @brief Driver operations, called with the device lock held. */
struct pbl_adc_ops {
  /** Optional. Bring the hardware up. */
  int (*init)(const struct pbl_adc *adc);
  /** Convert a channel once, in microvolts. */
  int (*read)(const struct pbl_adc *adc, uint32_t channel, int32_t *microvolt);
};

/** @brief Runtime state. */
struct pbl_adc_state {
  /** Device lock. */
  struct pbl_mutex lock;
};

/** @brief ADC. */
struct pbl_adc {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_adc_ops *ops;
  /** Runtime state. */
  struct pbl_adc_state *state;
  /** Number of channels. */
  uint8_t num_channels;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_adc_class;

int pbl_adc_dev_init(const struct pbl_device *dev);

#define PBL_ADC_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);   \
  static struct pbl_adc_state sym##_adc_state = {.lock = PBL_MUTEX_INITIALIZER}

#define PBL_ADC_INIT(sym, _name, _parent, _ops, _num_channels)                           \
  {                                                                                      \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_adc_dev_init, _parent, &pbl_adc_class), \
    .ops = (_ops),                                                                       \
    .state = &sym##_adc_state,                                                           \
    .num_channels = (_num_channels),                                                     \
  }
/** @endcond */

/** @} */
