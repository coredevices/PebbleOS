/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/mfd/driver.h>

/**
 * @defgroup drivers_mfd_nrf_cracen Nordic nRF54L CRACEN
 * @ingroup drivers
 * @brief Core of the CRACEN crypto accelerator.
 *
 * The core is a struct pbl_mfd_nrf_cracen device. It turns the parts of the accelerator on and off
 * for its users: the random number generator (@ref drivers_rng) and the cipher and hash engine
 * (@ref drivers_crypto).
 * @{
 */

/** @brief CRACEN. */
struct pbl_mfd_nrf_cracen {
  /** Device. */
  struct pbl_device dev;
  /** Wrapper registers. */
  uintptr_t wrapper;
  /** Engine registers. */
  uintptr_t core;
};

/** @brief The CRACEN of the SoC. */
extern const struct pbl_mfd_nrf_cracen pbl_mfd_nrf_cracen;

/**
 * @brief Turn parts of the accelerator on.
 *
 * @param cracen CRACEN.
 * @param parts CRACEN_ENABLE_* bits.
 */
void pbl_mfd_nrf_cracen_enable(const struct pbl_mfd_nrf_cracen *cracen, uint32_t parts);

/**
 * @brief Turn parts of the accelerator off.
 *
 * @param cracen CRACEN.
 * @param parts CRACEN_ENABLE_* bits.
 */
void pbl_mfd_nrf_cracen_disable(const struct pbl_mfd_nrf_cracen *cracen, uint32_t parts);

/** @cond INTERNAL_HIDDEN */
int pbl_mfd_nrf_cracen_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the CRACEN.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _wrapper Wrapper registers.
 * @param _core Engine registers.
 */
#define PBL_MFD_NRF_CRACEN_DEFINE(sym, _name, _wrapper, _core)                                  \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                 \
  const struct pbl_mfd_nrf_cracen sym = {                                                       \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_mfd_nrf_cracen_init, nullptr, &pbl_mfd_class), \
    .wrapper = (_wrapper),                                                                      \
    .core = (_core),                                                                            \
  };                                                                                            \
  PBL_DEVICE_REGISTER(sym, &sym.dev)

/** @} */
