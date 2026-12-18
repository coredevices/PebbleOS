/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/disk.h>
#include <pbl/drivers/mmc/driver.h>

/**
 * @defgroup drivers_disk_mmc MMC card disk
 * @ingroup drivers_disk
 * @brief @ref drivers_disk driver for the SD memory card behind an @ref drivers_mmc.
 *
 * The disk is a child of its host. Its init identifies the card, selects it and brings it to the
 * widest bus and fastest timing both the card and the host support; without a card it returns
 * @c -ENODEV, so the disk is absent. Sectors are the card's 512-byte blocks, read and written by
 * as many as the host moves per command. Writes return once the card has programmed them.
 *
 * @code{.c}
 * PBL_DISK_MMC_DEFINE(s_sd, "sdmmc2", &s_sdmmc2);
 * @endcode
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_disk_mmc_state {
  uint32_t sector_count;
  uint16_t rca;
  bool high_capacity;
  uint32_t switch_status[16];
};
/** @endcond */

/** @brief MMC card disk. */
struct pbl_disk_mmc {
  /** Disk, child of the host. */
  struct pbl_disk disk;
  /** Driver runtime state. */
  struct pbl_disk_mmc_state *state;
  /** Host. */
  const struct pbl_mmc_host *host;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_disk_ops pbl_disk_mmc_ops;
/** @endcond */

/**
 * @brief Define the disk of the card behind an MMC host.
 *
 * @param sym Symbol of the disk.
 * @param _name Name.
 * @param _host Host.
 */
#define PBL_DISK_MMC_DEFINE(sym, _name, _host)                             \
  PBL_DISK_STATE_DEFINE(sym);                                              \
  static struct pbl_disk_mmc_state sym##_mmc_state;                        \
  PBL_DEVICE_INSTANCE(sym, struct pbl_disk_mmc, struct pbl_disk, disk) = { \
    .disk = PBL_DISK_INIT(sym, _name, &(_host)->dev, &pbl_disk_mmc_ops),   \
    .state = &sym##_mmc_state,                                             \
    .host = (_host),                                                       \
  }

/** @} */
