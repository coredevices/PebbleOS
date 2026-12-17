/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/hyperbus/driver.h>
#include <pbl/drivers/memc/sf32lb_mpi.h>

/**
 * @defgroup drivers_hyperbus_sf32lb_mpi SF32LB MPI
 * @ingroup drivers_hyperbus
 * @brief @ref drivers_hyperbus controller driver for the SF32LB MPI.
 *
 * It calibrates the delay lines of the controller, turns the times the memory asks for into
 * clock cycles, and maps the memory through the system bus alias of the controller's window.
 * The bus runs at half the controller clock.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_hyperbus_sf32lb_mpi_data {
  uint8_t latency;
  bool calibrated;
  uint8_t sck;
  uint8_t dqs;
};
/** @endcond */

/** @brief SF32LB MPI HyperBus controller. */
struct pbl_hyperbus_sf32lb_mpi {
  /** Controller. */
  struct pbl_hyperbus bus;
  /** Core of the MPI. */
  const struct pbl_memc_sf32lb_mpi *mpi;
  /** Runtime data. */
  struct pbl_hyperbus_sf32lb_mpi_data *data;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_hyperbus_ops pbl_hyperbus_sf32lb_mpi_ops;
/** @endcond */

/**
 * @brief Define an SF32LB MPI HyperBus controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _mpi Core of the MPI, from PBL_MEMC_SF32LB_MPI_DEFINE().
 */
#define PBL_HYPERBUS_SF32LB_MPI_DEFINE(sym, _name, _mpi)                                   \
  PBL_DEVICE_STATE_DEFINE(sym);                                                            \
  static struct pbl_hyperbus_sf32lb_mpi_data sym##_data;                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_hyperbus_sf32lb_mpi, struct pbl_hyperbus, bus) = {   \
    .bus = PBL_HYPERBUS_INIT(sym, _name, &(_mpi)->memc.dev, &pbl_hyperbus_sf32lb_mpi_ops), \
    .mpi = (_mpi),                                                                         \
    .data = &sym##_data,                                                                   \
  }

/** @} */
