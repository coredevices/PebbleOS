/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/remoteproc.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_remoteproc_driver Remote processor drivers
 * @ingroup drivers_remoteproc
 * @brief Interface for remote processor drivers.
 *
 * A driver embeds a struct pbl_rproc in its instance, sets it up with PBL_RPROC_STATE_DEFINE()
 * and PBL_RPROC_INIT(), and implements the struct pbl_rproc_ops the class calls.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_rproc_class;
/** @endcond */

/** @brief Remote processor operations, implemented by the providers, called with the lock held. */
struct pbl_rproc_ops {
  /** Start the processor and its firmware. Returns 0 or a negative errno. */
  int (*start)(const struct pbl_rproc *rproc);
  /** Stop the processor. */
  void (*stop)(const struct pbl_rproc *rproc);
};

/** @brief Remote processor state, kept by the class. */
struct pbl_rproc_state {
  /** Serializes boot and shutdown. */
  struct pbl_mutex lock;
  /** Number of boots not yet shut down. */
  uint8_t power;
};

/** @brief Remote processor. */
struct pbl_rproc {
  /** Device. */
  struct pbl_device dev;
  /** Operations. */
  const struct pbl_rproc_ops *ops;
  /** State. */
  struct pbl_rproc_state *state;
};

/**
 * @brief Define the state of a remote processor, for providers.
 *
 * @param sym Remote processor symbol.
 */
#define PBL_RPROC_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);     \
  static struct pbl_rproc_state sym##_rproc_state = {.lock = PBL_MUTEX_INITIALIZER}

/**
 * @brief Initializer of a struct pbl_rproc, for providers.
 *
 * @param sym Remote processor symbol, with its PBL_RPROC_STATE_DEFINE().
 * @param _name Device name.
 * @param _init Device init function.
 * @param _parent Parent device, or NULL.
 * @param _ops Operations.
 */
#define PBL_RPROC_INIT(sym, _name, _init, _parent, _ops)                        \
  {                                                                             \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_rproc_class), \
    .ops = (_ops),                                                              \
    .state = &sym##_rproc_state,                                                \
  }

/**
 * @brief Boot a remote processor from its provider's init, for providers.
 *
 * The boot is counted as one no client shuts down, so the processor keeps running.
 * @param rproc Remote processor.
 * @return 0 on success, or a negative errno from the provider.
 */
int pbl_rproc_auto_boot(const struct pbl_rproc *rproc);

/** @} */
