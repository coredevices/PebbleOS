/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/display/mipi_dbi.h>

/**
 * @defgroup drivers_mipi_dbi_driver MIPI DBI host drivers
 * @ingroup drivers_mipi_dbi
 * @brief Interface for MIPI DBI host drivers.
 *
 * A driver embeds a struct pbl_mipi_dbi in its instance, sets it up with PBL_MIPI_DBI_INIT(), and
 * implements the struct pbl_mipi_dbi_ops the class calls.
 * @{
 */

/** @brief Driver operations. */
struct pbl_mipi_dbi_ops {
  /** Send a command and its @p len parameters. Returns 0 or a negative errno. */
  int (*command_write)(const struct pbl_mipi_dbi *dbi, uint8_t cmd, const uint8_t *data,
                       size_t len);
  /** Send a command and read @p len bytes back. Returns 0 or a negative errno. */
  int (*command_read)(const struct pbl_mipi_dbi *dbi, uint8_t cmd, uint8_t *data, size_t len);
};

/** @brief MIPI DBI host. */
struct pbl_mipi_dbi {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_mipi_dbi_ops *ops;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_mipi_dbi_class;
/** @endcond */

/**
 * @brief Initializer for the struct pbl_mipi_dbi of host @p sym.
 *
 * The host has no init of its own: it is a function of its controller, which sets it up before
 * it brings the panel up.
 *
 * @param sym Symbol of the host instance, with its state defined by PBL_DEVICE_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_MIPI_DBI_INIT(sym, _name, _parent, _ops)                                 \
  {                                                                                  \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, nullptr, _parent, &pbl_mipi_dbi_class), \
    .ops = (_ops),                                                                   \
  }

/** @} */
