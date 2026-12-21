/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/memc/sf32lb_mpi.h>
#include <pbl/util/bits.h>

#include <hardware/sf32lb52_mpi.h>

/**
 * @defgroup drivers_memc_sf32lb_mpi_octal SF32LB MPI octal bus
 * @ingroup drivers_memc_sf32lb_mpi
 * @brief What the drivers of the octal DDR buses of the SF32LB MPI have in common.
 *
 * The controller speaks HyperBus and Xccela with the same commands, timings and delay lines. The
 * bus runs at half the controller clock.
 * @{
 */

/** @brief Protocol of the bus. */
enum pbl_memc_sf32lb_mpi_octal_protocol {
  /** Xccela. */
  PBL_MEMC_SF32LB_MPI_OCTAL_XCCELA,
  /** HyperBus. */
  PBL_MEMC_SF32LB_MPI_OCTAL_HYPERBUS,
};

/** @brief What the memory needs of the bus. */
struct pbl_memc_sf32lb_mpi_octal_timing {
  /** Longest time CS may stay low, in nanoseconds. */
  uint32_t cs_low_max_ns;
  /** Shortest time CS stays high between accesses, in nanoseconds. */
  uint16_t cs_high_min_ns;
  /** Shortest time between a read and the next access, in nanoseconds. */
  uint16_t read_recovery_ns;
};

/** @brief Calibrated delay lines. */
struct pbl_memc_sf32lb_mpi_octal_delays {
  /** Whether the delays are set. */
  bool calibrated;
  /** Clock delay. */
  uint8_t sck;
  /** Strobe delay. */
  uint8_t dqs;
};

/**
 * @brief Command configuration, with an octal instruction and a 4-byte octal address.
 *
 * @param dcyc Dummy cycles.
 * @param abmode Mode of the alternate byte.
 * @param dmode Mode of the data.
 * @return Value of a CCR register.
 */
static inline uint32_t pbl_memc_sf32lb_mpi_octal_ccr(uint32_t dcyc, uint32_t abmode,
                                                     uint32_t dmode) {
  return PBL_FIELD_PREP(MPI_CCR_IMODE_MASK, MPI_CCR_MODE_OCTAL_DTR) |
         PBL_FIELD_PREP(MPI_CCR_ADMODE_MASK, MPI_CCR_MODE_OCTAL_DTR) |
         PBL_FIELD_PREP(MPI_CCR_ADSIZE_MASK, MPI_CCR_ADSIZE_4) |
         PBL_FIELD_PREP(MPI_CCR_ABMODE_MASK, abmode) | PBL_FIELD_PREP(MPI_CCR_DCYC_MASK, dcyc) |
         PBL_FIELD_PREP(MPI_CCR_DMODE_MASK, dmode);
}

/**
 * @brief Prepare and ungate the controller.
 *
 * @param mpi Controller.
 * @return 0 or a negative errno.
 */
int pbl_memc_sf32lb_mpi_octal_enable(const struct pbl_memc_sf32lb_mpi *mpi);

/**
 * @brief Gate the controller. Callable with interrupts disabled.
 *
 * @param mpi Controller.
 */
void pbl_memc_sf32lb_mpi_octal_disable(const struct pbl_memc_sf32lb_mpi *mpi);

/**
 * @brief Get the bus clock rate.
 *
 * @param mpi Controller.
 * @param[out] rate_hz Rate, in Hz.
 * @return 0 or a negative errno.
 */
int pbl_memc_sf32lb_mpi_octal_get_rate(const struct pbl_memc_sf32lb_mpi *mpi, uint32_t *rate_hz);

/**
 * @brief Calibrate the delay lines and set the protocol and timings of the bus.
 *
 * @param mpi Controller, enabled.
 * @param protocol Protocol.
 * @param timing Timings.
 * @param delays Delays, kept by the caller.
 * @return 0 or a negative errno.
 */
int pbl_memc_sf32lb_mpi_octal_configure(const struct pbl_memc_sf32lb_mpi *mpi,
                                        enum pbl_memc_sf32lb_mpi_octal_protocol protocol,
                                        const struct pbl_memc_sf32lb_mpi_octal_timing *timing,
                                        struct pbl_memc_sf32lb_mpi_octal_delays *delays);

/**
 * @brief Run a command, with its data in DR. Callable with interrupts disabled.
 *
 * @param mpi Controller, enabled.
 * @param ccr Command configuration.
 * @param opcode Instruction.
 * @param addr Address.
 * @return 0 or a negative errno.
 */
int pbl_memc_sf32lb_mpi_octal_cmd(const struct pbl_memc_sf32lb_mpi *mpi, uint32_t ccr,
                                  uint8_t opcode, uint32_t addr);

/**
 * @brief Pulse CS. Callable with interrupts disabled.
 *
 * @param mpi Controller, enabled.
 * @return 0 or a negative errno.
 */
int pbl_memc_sf32lb_mpi_octal_wake(const struct pbl_memc_sf32lb_mpi *mpi);

/** @} */
