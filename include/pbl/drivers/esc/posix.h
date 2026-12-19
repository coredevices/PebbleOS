/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/esc/driver.h>

/**
 * @defgroup drivers_esc_posix POSIX
 * @ingroup drivers_esc
 * @brief @ref drivers_esc of a native build, on a Linux network interface.
 *
 * The controller is the last slave of the segment on the interface given with the @c -E option
 * of the native build, as one end of a veth pair whose other end a master drives: it processes
 * the EtherCAT frames it receives there and sends them back. It has 8 FMMUs, bit-oriented, 8
 * SyncManagers, 8 KB of process data RAM, 64-bit distributed clocks with SYNC0, and the SII
 * given with pbl_esc_set_sii(), an EEPROM image of little-endian words, which the master reads
 * and writes in memory only. Its watchdogs never expire. Without an interface, the controller is
 * not ready.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_esc pbl_esc_posix;
/** @endcond */

/** @brief The POSIX EtherCAT slave controller. */
#define POSIX_ESC (&pbl_esc_posix)

/** @} */
