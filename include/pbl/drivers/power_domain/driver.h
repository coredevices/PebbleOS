/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/power_domain.h>

/**
 * @defgroup drivers_power_domain_driver Power domain provider drivers
 * @ingroup drivers_power_domain
 * @brief Interface for power domain provider drivers.
 *
 * A driver embeds a struct pbl_power_domain_provider in its instance, sets it up with
 * PBL_POWER_DOMAIN_PROVIDER_STATE_DEFINE() and PBL_POWER_DOMAIN_PROVIDER_INIT(), and implements
 * the struct pbl_power_domain_provider_ops the class calls.
 * @{
 */

/** @brief Power domain provider driver operations. */
struct pbl_power_domain_provider_ops {
  /** Set the performance state of a domain. Returns 0 or a negative errno. */
  int (*set_performance_state)(const struct pbl_power_domain_provider *provider, uint32_t id,
                               uint32_t level);
};

/** @brief A power domain provider. */
struct pbl_power_domain_provider {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_power_domain_provider_ops *ops;
  /** Performance state of each domain, 0 until one is set. */
  uint32_t *levels;
  /** Number of domains. */
  uint16_t num_domains;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_power_domain_provider_class;
/** @endcond */

/**
 * @brief Define the class state of power domain provider @p sym, for the driver's define macro.
 *
 * @param sym Symbol of the provider instance.
 * @param _num_domains Number of domains.
 */
#define PBL_POWER_DOMAIN_PROVIDER_STATE_DEFINE(sym, _num_domains) \
  PBL_DEVICE_STATE_DEFINE(sym);                                   \
  static uint32_t sym##_pd_levels[_num_domains]

/**
 * @brief Initializer for the struct pbl_power_domain_provider of provider @p sym.
 *
 * @param sym Symbol of the provider instance, with its state defined by
 * PBL_POWER_DOMAIN_PROVIDER_STATE_DEFINE().
 * @param _name Name.
 * @param _init Device init function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_POWER_DOMAIN_PROVIDER_INIT(sym, _name, _init, _parent, _ops)                        \
  {                                                                                             \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_power_domain_provider_class), \
    .ops = (_ops),                                                                              \
    .levels = sym##_pd_levels,                                                                  \
    .num_domains = sizeof(sym##_pd_levels) / sizeof(sym##_pd_levels[0]),                        \
  }

/** @} */
