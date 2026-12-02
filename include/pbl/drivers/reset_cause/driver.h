/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/device.h>
#include <pbl/drivers/reset_cause.h>

/**
 * @defgroup drivers_reset_cause_driver Reset cause drivers
 * @ingroup drivers_reset_cause
 * @brief Interface for reset cause drivers.
 *
 * A driver embeds a struct pbl_reset_cause in its instance, sets it up with
 * PBL_RESET_CAUSE_STATE_DEFINE() and PBL_RESET_CAUSE_INIT(), and implements the
 * struct pbl_reset_cause_ops the class calls.
 * @{
 */

/** @brief Reset cause driver operations. */
struct pbl_reset_cause_ops {
  /** Read the causes latched by the hardware, as PBL_RESET_CAUSE_* flags. */
  int (*read)(const struct pbl_reset_cause *rc, pbl_reset_cause_t *causes);
  /** Clear the causes latched by the hardware. */
  int (*clear)(const struct pbl_reset_cause *rc);
};

/** @brief Reset cause. */
struct pbl_reset_cause {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_reset_cause_ops *ops;
  /** Causes read when the device came up. */
  pbl_reset_cause_t *causes;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_reset_cause_class;
int pbl_reset_cause_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the class state of a reset cause.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_RESET_CAUSE_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);           \
  static pbl_reset_cause_t sym##_reset_causes

/**
 * @brief Initialize a struct pbl_reset_cause.
 *
 * @param sym Symbol of the instance, as passed to PBL_RESET_CAUSE_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_RESET_CAUSE_INIT(sym, _name, _parent, _ops)                         \
  {                                                                             \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_reset_cause_dev_init, _parent, \
                                 &pbl_reset_cause_class),                       \
    .ops = (_ops),                                                              \
    .causes = &sym##_reset_causes,                                              \
  }

/** @} */
