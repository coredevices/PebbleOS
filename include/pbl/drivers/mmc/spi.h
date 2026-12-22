/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/mmc/driver.h>
#include <pbl/drivers/regulator.h>
#include <pbl/drivers/spi.h>

/**
 * @defgroup drivers_mmc_spi MMC over SPI
 * @ingroup drivers_mmc
 * @brief @ref drivers_mmc for a card wired to an SPI bus, in its SPI mode.
 *
 * The host has @ref PBL_MMC_CAP_SPI. It checks the CRC of the blocks it reads and sends the one
 * of the commands and of the blocks it writes. A transfer that needs the bus for longer than a
 * command keeps it from the other devices on it, as the card only shares it between commands.
 *
 * @code{.c}
 * PBL_MMC_SPI_DEFINE(s_sd, "sd", &s_spi1, 0, 24000000, 200, &s_vcc, 0, PBL_GPIO(&s_gpio1, 27, 0));
 * @endcode
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_mmc_spi_state {
  struct pbl_spi_dev spi;
  bool powered;
};
/** @endcond */

/** @brief Card on an SPI bus. */
struct pbl_mmc_spi {
  /** Host, child of the bus. */
  struct pbl_mmc_host host;
  /** Driver runtime state. */
  struct pbl_mmc_spi_state *state;
  /** Supply of the card, or NULL. */
  const struct pbl_regulator *vmmc;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_mmc_host_ops pbl_mmc_spi_ops;
/** @endcond */

/**
 * @brief Define the host of a card on an SPI bus.
 *
 * @param sym Symbol of the host.
 * @param _name Name.
 * @param _bus SPI bus.
 * @param _cs Chip select index.
 * @param _max_hz Highest clock, in Hz.
 * @param _cd_debounce_ms Time the card detect pin stays unchanged before its listeners hear of
 *                        it, in ms.
 * @param _vmmc Supply of the card, or NULL.
 * @param _flags @c PBL_MMC_CAP_* flags, besides @ref PBL_MMC_CAP_SPI.
 * @param ... Card detect pin, from PBL_GPIO(), or PBL_GPIO_NONE.
 */
#define PBL_MMC_SPI_DEFINE(sym, _name, _bus, _cs, _max_hz, _cd_debounce_ms, _vmmc, _flags, ...)    \
  PBL_MMC_HOST_STATE_DEFINE(sym);                                                                  \
  static struct pbl_mmc_spi_state sym##_mmc_spi_state = {                                          \
    .spi = PBL_SPI_DEV(_bus, _cs, _max_hz, PBL_SPI_MODE_0),                                        \
  };                                                                                               \
  PBL_DEVICE_INSTANCE(sym, struct pbl_mmc_spi, struct pbl_mmc_host, host) = {                      \
    .host = PBL_MMC_HOST_INIT(sym, _name, &(_bus)->dev, &pbl_mmc_spi_ops, _max_hz, 1U, UINT16_MAX, \
                              (_flags) | PBL_MMC_CAP_SPI, _cd_debounce_ms, __VA_ARGS__),           \
    .state = &sym##_mmc_spi_state,                                                                 \
    .vmmc = (_vmmc),                                                                               \
  }

/** @} */
