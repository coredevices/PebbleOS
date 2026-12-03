/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/display/mipi_dsi.h>

#include <sys/types.h>

/**
 * @defgroup drivers_mipi_dsi_driver MIPI DSI host drivers
 * @ingroup drivers_mipi_dsi
 * @brief Interface for MIPI DSI host drivers.
 *
 * A driver embeds a struct pbl_mipi_dsi_host in its instance, sets it up with
 * PBL_MIPI_DSI_HOST_INIT(), and implements the struct pbl_mipi_dsi_host_ops the class calls.
 * @{
 */

/** @brief A packet to send, and what to read back. */
struct pbl_mipi_dsi_msg {
  /** Virtual channel. */
  uint8_t channel;
  /** Data type. */
  uint8_t type;
  /** Send in low power. */
  bool lpm;
  /** Payload, the parameters of a short packet or the data of a long one. */
  const uint8_t *tx_buf;
  /** Payload length. */
  size_t tx_len;
  /** Buffer for the response to a read, or NULL. */
  uint8_t *rx_buf;
  /** Bytes to read back. */
  size_t rx_len;
};

/** @brief Host operations. */
struct pbl_mipi_dsi_host_ops {
  /** Set the link up for a device and start it. Returns 0 or a negative errno. */
  int (*attach)(const struct pbl_mipi_dsi_host *host, const struct pbl_mipi_dsi_device *dsi);
  /** Stop the link. Returns 0 or a negative errno. */
  int (*detach)(const struct pbl_mipi_dsi_host *host, const struct pbl_mipi_dsi_device *dsi);
  /** Send a packet and read the response. Returns the bytes read or sent, or a negative errno. */
  ssize_t (*transfer)(const struct pbl_mipi_dsi_host *host, const struct pbl_mipi_dsi_msg *msg);
};

/** @brief Host. */
struct pbl_mipi_dsi_host {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_mipi_dsi_host_ops *ops;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_mipi_dsi_class;
/** @endcond */

/**
 * @brief Initializer of a host.
 *
 * @param sym Symbol of the host.
 * @param _name Name.
 * @param _init Device initialization function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_MIPI_DSI_HOST_INIT(sym, _name, _init, _parent, _ops)                   \
  {                                                                                \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_mipi_dsi_class), \
    .ops = (_ops),                                                                 \
  }

/** @} */
