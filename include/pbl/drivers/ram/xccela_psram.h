/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/ram/driver.h>
#include <pbl/drivers/regulator.h>
#include <pbl/drivers/xccela.h>

/**
 * @defgroup drivers_ram_xccela_psram Xccela PSRAM
 * @ingroup drivers_ram
 * @brief @ref drivers_ram driver for PSRAM with an Xccela interface.
 *
 * It knows the memory, not the controller it is on: its mode registers, the latency its clock
 * needs, and how it sleeps. It reaches it through its @ref drivers_xccela controller, and takes
 * its size from its mode registers.
 *
 * Off, the memory is in deep power-down and its controller is gated; powering it on wakes it up
 * and sets it up again. In deep sleep it is in half sleep, which keeps its contents.
 * @{
 */

/** @brief Xccela PSRAM. */
struct pbl_ram_xccela_psram {
  /** RAM device. */
  struct pbl_ram ram;
  /** Controller the memory is on. */
  const struct pbl_xccela *bus;
  /** Supply, or NULL. */
  const struct pbl_regulator *vcc;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_ram_ops pbl_ram_xccela_psram_ops;
/** @endcond */

/**
 * @brief Define an Xccela PSRAM.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _bus Controller, a @ref drivers_xccela device.
 * @param _vcc Supply, or NULL.
 */
#define PBL_RAM_XCCELA_PSRAM_DEFINE(sym, _name, _bus, _vcc)                      \
  PBL_RAM_STATE_DEFINE(sym);                                                     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_ram_xccela_psram, struct pbl_ram, ram) = { \
    .ram = PBL_RAM_INIT(sym, _name, &(_bus)->dev, &pbl_ram_xccela_psram_ops),    \
    .bus = (_bus),                                                               \
    .vcc = (_vcc),                                                               \
  }

/** @} */
