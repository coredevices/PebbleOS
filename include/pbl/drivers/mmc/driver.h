/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/mmc.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_mmc_driver MMC host drivers
 * @ingroup drivers_mmc
 * @brief Interface for MMC host drivers.
 *
 * A driver embeds a struct pbl_mmc_host in its instance, sets it up with
 * PBL_MMC_HOST_STATE_DEFINE() and PBL_MMC_HOST_INIT(), and implements the struct
 * pbl_mmc_host_ops the class calls. The class calls the operations with the host claimed, so
 * they need no lock of their own.
 * @{
 */

struct pbl_mmc_host_ops;
struct pbl_mmc_host_state;

/** @brief MMC host. */
struct pbl_mmc_host {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_mmc_host_ops *ops;
  /** Runtime state. */
  struct pbl_mmc_host_state *state;
  /** What the host supports. */
  struct pbl_mmc_caps caps;
};

/** @brief Host driver operations. */
struct pbl_mmc_host_ops {
  /** Optional. Bring the controller up, with the card unpowered. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_mmc_host *host);
  /** Apply I/O settings the class has checked. Returns 0 or a negative errno. */
  int (*set_ios)(const struct pbl_mmc_host *host, const struct pbl_mmc_ios *ios);
  /**
   * Send a command, with the blocks the class has checked against the host's capabilities, and
   * wait for its outcome, as pbl_mmc_request() describes. Returns 0 or a negative errno.
   */
  int (*request)(const struct pbl_mmc_host *host, struct pbl_mmc_cmd *cmd,
                 const struct pbl_mmc_data *data);
};

/** @cond INTERNAL_HIDDEN */
struct pbl_mmc_host_state {
  struct pbl_mutex lock;
};

extern const struct pbl_device_class pbl_mmc_host_class;
int pbl_mmc_host_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the runtime state of a host.
 *
 * @param sym Symbol of the host.
 */
#define PBL_MMC_HOST_STATE_DEFINE(sym)                      \
  PBL_DEVICE_STATE_DEFINE(sym);                             \
  static struct pbl_mmc_host_state sym##_mmc_host_state = { \
    .lock = PBL_MUTEX_INITIALIZER,                          \
  }

/**
 * @brief Initializer of a host.
 *
 * @param sym Symbol of the host, with its state defined by PBL_MMC_HOST_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _max_hz Highest card clock, in Hz.
 * @param _bus_width Data lines wired to the card: 1, 4 or 8.
 * @param _max_blocks Most blocks one command moves.
 * @param _flags @c PBL_MMC_CAP_* flags.
 */
#define PBL_MMC_HOST_INIT(sym, _name, _parent, _ops, _max_hz, _bus_width, _max_blocks, _flags)     \
  {                                                                                                \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_mmc_host_dev_init, _parent, &pbl_mmc_host_class), \
    .ops = (_ops),                                                                                 \
    .state = &sym##_mmc_host_state,                                                                \
    .caps = {                                                                                      \
      .max_hz = (_max_hz),                                                                         \
      .bus_width = (_bus_width),                                                                   \
      .max_blocks = (_max_blocks),                                                                 \
      .flags = (_flags),                                                                           \
    },                                                                                             \
  }

/** @} */
