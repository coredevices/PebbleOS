/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pbl/device.h>
#include <pbl/drivers/input.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_input_driver Input device drivers
 * @ingroup drivers_input
 * @brief Interface for input device drivers.
 *
 * A driver embeds a struct pbl_input in its instance, sets it up with PBL_INPUT_STATE_DEFINE()
 * and PBL_INPUT_INIT(), and implements the struct pbl_input_ops the class calls, if it can be
 * inhibited.
 * @{
 */

/** @brief Input device driver operations, called with the device lock held. */
struct pbl_input_ops {
  /** Stop reporting and power the device down. */
  int (*inhibit)(const struct pbl_input *input);
  /** Power the device up and resume reporting. */
  int (*uninhibit)(const struct pbl_input *input);
};

/** @brief Input device runtime state. */
struct pbl_input_state {
  /** Device lock. */
  struct pbl_mutex lock;
  /** Inhibited. */
  bool inhibited;
};

/** @brief Input device. */
struct pbl_input {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations, NULL if the device cannot be inhibited. */
  const struct pbl_input_ops *ops;
  /** Runtime state. */
  struct pbl_input_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_input_class;
/** @endcond */

/**
 * @brief Define the class state of an input device.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_INPUT_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);     \
  static struct pbl_input_state sym##_input_state = {.lock = PBL_MUTEX_INITIALIZER}

/**
 * @brief Initialize a struct pbl_input.
 *
 * @param sym Symbol of the instance, as passed to PBL_INPUT_STATE_DEFINE().
 * @param _name Device name.
 * @param _init Init function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations, or NULL.
 */
#define PBL_INPUT_INIT(sym, _name, _init, _parent, _ops)                        \
  {                                                                             \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_input_class), \
    .ops = (_ops),                                                              \
    .state = &sym##_input_state,                                                \
  }

/** @} */
