/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/memc/sf32lb_mpi.h>
#include <pbl/drivers/xccela/driver.h>

/**
 * @defgroup drivers_xccela_sf32lb58_mpi SF32LB58 MPI
 * @ingroup drivers_xccela
 * @brief @ref drivers_xccela controller driver for the SF32LB58 MPI.
 *
 * The bus runs at half the controller clock, up to 168 MHz. The delay lines of the controller take
 * fixed values for each range of rates, as it has no way to measure them. The memory is mapped
 * through the system bus alias of the controller's window.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_xccela_sf32lb58_mpi_data {
  uint8_t reg_latency;
};
/** @endcond */

/** @brief SF32LB58 MPI Xccela bus controller. */
struct pbl_xccela_sf32lb58_mpi {
  /** Controller. */
  struct pbl_xccela bus;
  /** Core of the MPI. */
  const struct pbl_memc_sf32lb_mpi *mpi;
  /** Runtime data. */
  struct pbl_xccela_sf32lb58_mpi_data *data;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_xccela_ops pbl_xccela_sf32lb58_mpi_ops;
/** @endcond */

/**
 * @brief Define an SF32LB58 MPI Xccela bus controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _mpi Core of the MPI, from PBL_MEMC_SF32LB_MPI_DEFINE().
 */
#define PBL_XCCELA_SF32LB58_MPI_DEFINE(sym, _name, _mpi)                                 \
  PBL_DEVICE_STATE_DEFINE(sym);                                                          \
  static struct pbl_xccela_sf32lb58_mpi_data sym##_data;                                 \
  PBL_DEVICE_INSTANCE(sym, struct pbl_xccela_sf32lb58_mpi, struct pbl_xccela, bus) = {   \
    .bus = PBL_XCCELA_INIT(sym, _name, &(_mpi)->memc.dev, &pbl_xccela_sf32lb58_mpi_ops), \
    .mpi = (_mpi),                                                                       \
    .data = &sym##_data,                                                                 \
  }

/** @} */
