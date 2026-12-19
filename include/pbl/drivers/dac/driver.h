/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/dac.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_dac_driver DAC drivers
 * @ingroup drivers_dac
 * @brief Interface for DAC drivers.
 *
 * A driver embeds a struct pbl_dac in its instance, sets it up with PBL_DAC_STATE_DEFINE() and
 * PBL_DAC_INIT(), and implements the struct pbl_dac_ops the class calls.
 * @{
 */

/** @brief Driver operations, called with the device lock held. */
struct pbl_dac_ops {
  /** Optional. Bring the hardware up. */
  int (*init)(const struct pbl_dac *dac);
  /** Set the output of a channel, in microvolts. */
  int (*write)(const struct pbl_dac *dac, uint32_t channel, int32_t microvolt);
};

/** @brief Runtime state of a DAC. */
struct pbl_dac_state {
  /** Device lock. */
  struct pbl_mutex lock;
};

/** @brief DAC. */
struct pbl_dac {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_dac_ops *ops;
  /** Runtime state. */
  struct pbl_dac_state *state;
  /** Number of channels. */
  uint8_t num_channels;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_dac_class;
int pbl_dac_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the runtime state of a DAC.
 *
 * @param sym Symbol of the DAC.
 */
#define PBL_DAC_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);   \
  static struct pbl_dac_state sym##_dac_state = {.lock = PBL_MUTEX_INITIALIZER}

/**
 * @brief Initializer for a struct pbl_dac.
 *
 * @param sym Symbol of the DAC, given to PBL_DAC_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or nullptr.
 * @param _ops Driver operations.
 * @param _num_channels Number of channels.
 */
#define PBL_DAC_INIT(sym, _name, _parent, _ops, _num_channels)                           \
  {                                                                                      \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_dac_dev_init, _parent, &pbl_dac_class), \
    .ops = (_ops),                                                                       \
    .state = &sym##_dac_state,                                                           \
    .num_channels = (_num_channels),                                                     \
  }

/** @} */
