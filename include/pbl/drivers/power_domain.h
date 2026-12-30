/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_power_domain Power domain
 * @ingroup drivers
 * @brief Power domain class.
 *
 * A power domain provider is a struct pbl_power_domain_provider device with one or more domains,
 * each identified by a provider-specific number. A domain runs at a performance state, a level
 * whose meaning is the provider's, as the voltage mode its clocks need, as Linux power domains
 * do. A consumer holds a struct pbl_power_domain, lists the provider among its device
 * dependencies, and sets the performance state it needs before it raises its clocks:
 *
 * @code{.c}
 * static const struct pbl_power_domain s_pd = PBL_POWER_DOMAIN(&dt_pmuc, 0);
 *
 * pbl_power_domain_set_performance_state(&s_pd, 4);
 * @endcode
 *
 * Each domain has one consumer: its state is the last one set.
 * @{
 */

struct pbl_power_domain_provider;

/** @brief A power domain, as used by a consumer. */
struct pbl_power_domain {
  /** Provider. */
  const struct pbl_power_domain_provider *provider;
  /** Domain number on the provider. */
  uint32_t id;
};

/**
 * @brief Initializer for a struct pbl_power_domain.
 *
 * @param _provider Power domain provider.
 * @param _id Domain number, from the provider's binding header.
 */
#define PBL_POWER_DOMAIN(_provider, _id) {.provider = (_provider), .id = (_id)}

/**
 * @brief Set the performance state of a power domain.
 *
 * @param pd Power domain.
 * @param level Performance state, as the provider defines it.
 * @return 0, @c -EINVAL for an unknown domain or state, or another negative errno.
 */
int pbl_power_domain_set_performance_state(const struct pbl_power_domain *pd, uint32_t level);

/**
 * @brief Get the performance state of a power domain.
 *
 * @param pd Power domain.
 * @return The last state set, 0 if none.
 */
uint32_t pbl_power_domain_get_performance_state(const struct pbl_power_domain *pd);

/** @} */
