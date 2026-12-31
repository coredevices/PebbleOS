/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/disk.h>
#include <pbl/drivers/mmc/driver.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_disk_mmc MMC card disk
 * @ingroup drivers_disk
 * @brief @ref drivers_disk driver for the SD memory card behind an @ref drivers_mmc.
 *
 * The disk is a child of its host. It identifies the card, selects it and brings it to the widest
 * bus and fastest timing both the card and the host support. Sectors are the card's 512-byte
 * blocks, read and written by as many as the host moves per command. Writes return once the card
 * has programmed them.
 *
 * The card is its medium: without one the disk fails with @c -ENXIO. It looks for a card at
 * init, when the card detect of the host changes, every second on a host that cannot tell whether
 * it has a card, and after a transfer failed, and reports the card coming and going to the
 * listeners of the disk. On a host whose card cannot be removed it looks at init only, which
 * fails without a card.
 *
 * With @ref PBL_MMC_CAP_POWER_OFF_CARD, the card is powered off 3 seconds after its last transfer,
 * and identified again for the next one, which takes longer then. If it is another card by then,
 * the transfer fails and the disk reports a new medium. A host that cannot tell whether it has a
 * card keeps it on.
 *
 * A buffer not aligned to @ref PBL_MMC_DATA_ALIGN costs a copy: a read goes to the aligned part
 * of the buffer and is moved down, its last sector through a bounce buffer; a write goes through
 * the bounce buffer, @c CONFIG_DISK_MMC_BOUNCE_SECTORS sectors at a time.
 *
 * @code{.c}
 * PBL_DISK_MMC_DEFINE(s_sd, "sdmmc2", &s_sdmmc2);
 * @endcode
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_disk_mmc;

struct pbl_disk_mmc_state {
  const struct pbl_disk_mmc *mmc;
  struct pbl_mmc_listener listener;
  struct pbl_delayed_work rescan;
  struct pbl_delayed_work idle;
  uint32_t sector_count;
  uint32_t init_hz;
  uint32_t cid[4];
  uint16_t rca;
  bool high_capacity;
  bool present;
  bool off;
  uint8_t switch_status[PBL_DCACHE_ROUND_UP(64U)] PBL_ALIGNED(PBL_MMC_DATA_ALIGN);
  uint8_t bounce[CONFIG_DISK_MMC_BOUNCE_SECTORS * 512U] PBL_ALIGNED(PBL_MMC_DATA_ALIGN);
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
