/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/display/mipi_dcs.h>

/**
 * @defgroup drivers_mipi_dbi MIPI DBI
 * @ingroup drivers
 * @brief MIPI DBI hosts.
 *
 * A host is the controller a panel with its own frame memory is wired to, which sends the panel
 * its commands and the pixels of the display. The driver of the panel, a child of the host, sends
 * its own commands through this interface without knowing which host it is on: those of its power
 * sequence, and settings such as its brightness. The host sends the pixels.
 *
 * Commands are MIPI DCS commands, from @ref drivers_mipi_dcs, or the panel's own, with their
 * parameters.
 * @{
 */

struct pbl_mipi_dbi;

/**
 * @brief Send a command to the panel.
 *
 * @param dbi Host, whose controller is set up.
 * @param cmd Command.
 * @param data Parameters, or NULL.
 * @param len Number of parameters.
 * @return 0 or a negative errno.
 */
int pbl_mipi_dbi_command_write(const struct pbl_mipi_dbi *dbi, uint8_t cmd, const uint8_t *data,
                               size_t len);

/**
 * @brief Send a command to the panel and read its answer.
 *
 * @param dbi Host, whose controller is set up.
 * @param cmd Command.
 * @param[out] data Bytes read.
 * @param len Number of bytes to read.
 * @return 0 or a negative errno.
 */
int pbl_mipi_dbi_command_read(const struct pbl_mipi_dbi *dbi, uint8_t cmd, uint8_t *data,
                              size_t len);

/** @} */
