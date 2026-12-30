/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/display/mipi_dbi/driver.h>

PBL_DEVICE_CLASS_DEFINE(pbl_mipi_dbi_class, "mipi_dbi");

int pbl_mipi_dbi_command_write(const struct pbl_mipi_dbi *dbi, uint8_t cmd, const uint8_t *data,
                               size_t len) {
  return dbi->ops->command_write(dbi, cmd, data, len);
}

int pbl_mipi_dbi_command_read(const struct pbl_mipi_dbi *dbi, uint8_t cmd, uint8_t *data,
                              size_t len) {
  return dbi->ops->command_read(dbi, cmd, data, len);
}
