/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_mdio MDIO
 * @ingroup drivers
 * @brief MDIO bus class.
 *
 * The management bus of Ethernet PHYs, as IEEE 802.3 clause 22 defines it: up to 32 PHYs, each
 * with 32 registers of 16 bits. A PHY is a child of its bus, at the address its devicetree
 * @c reg gives.
 *
 * @code{.c}
 * uint16_t bmsr;
 *
 * ret = pbl_mdio_read(mdio, 0U, 1U, &bmsr);
 * @endcode
 * @{
 */

/** Number of PHY addresses on a bus. */
#define PBL_MDIO_NUM_ADDRS 32U

/** Number of registers of a PHY. */
#define PBL_MDIO_NUM_REGS 32U

struct pbl_mdio;

/** @brief MDIO driver operations, called with the bus lock held. */
struct pbl_mdio_ops {
  /** Optional. Set the controller up. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_mdio *mdio);
  /** Read register @p reg of the PHY at @p addr. Returns 0 or a negative errno. */
  int (*read)(const struct pbl_mdio *mdio, uint8_t addr, uint8_t reg, uint16_t *val);
  /** Write register @p reg of the PHY at @p addr. Returns 0 or a negative errno. */
  int (*write)(const struct pbl_mdio *mdio, uint8_t addr, uint8_t reg, uint16_t val);
};

/** @cond INTERNAL_HIDDEN */
struct pbl_mdio_state {
  struct pbl_mutex lock;
};
/** @endcond */

/** @brief MDIO bus. */
struct pbl_mdio {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_mdio_ops *ops;
  /** Runtime state. */
  struct pbl_mdio_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_mdio_class;

int pbl_mdio_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the runtime state of an MDIO bus.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_MDIO_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);    \
  static struct pbl_mdio_state sym##_mdio_state = {.lock = PBL_MUTEX_INITIALIZER}

/**
 * @brief Initialize a struct pbl_mdio.
 *
 * @param sym Symbol of the instance, as passed to PBL_MDIO_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_MDIO_INIT(sym, _name, _parent, _ops)                                           \
  {                                                                                        \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_mdio_dev_init, _parent, &pbl_mdio_class), \
    .ops = (_ops),                                                                         \
    .state = &sym##_mdio_state,                                                            \
  }

/**
 * @brief Read a PHY register.
 *
 * @param mdio MDIO bus.
 * @param addr PHY address, below @ref PBL_MDIO_NUM_ADDRS.
 * @param reg Register, below @ref PBL_MDIO_NUM_REGS.
 * @param[out] val Register value.
 * @return 0, @c -EINVAL for an address or register out of range, or another negative errno.
 */
int pbl_mdio_read(const struct pbl_mdio *mdio, uint8_t addr, uint8_t reg, uint16_t *val);

/**
 * @brief Write a PHY register.
 *
 * @param mdio MDIO bus.
 * @param addr PHY address, below @ref PBL_MDIO_NUM_ADDRS.
 * @param reg Register, below @ref PBL_MDIO_NUM_REGS.
 * @param val Register value.
 * @return 0, @c -EINVAL for an address or register out of range, or another negative errno.
 */
int pbl_mdio_write(const struct pbl_mdio *mdio, uint8_t addr, uint8_t reg, uint16_t val);

/** @} */
