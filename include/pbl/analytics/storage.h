/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>

#include <pbl/kernel/section.h>

/**
 * @defgroup analytics_storage Analytics storage
 * @ingroup analytics
 * @brief Destinations of the heartbeat records.
 *
 * A storage is defined with @ref PBL_ANALYTICS_STORAGE_DEFINE, and gets every heartbeat record.
 * Storages are initialized from pbl_analytics_init(), so whatever they depend on must be ready
 * by then. Both operations run on the system work queue.
 * @{
 */

/** @brief Storage. */
struct pbl_analytics_storage {
  /** Name. */
  const char *name;
  /**
   * Initialize the storage. Optional.
   *
   * @param len Record length in bytes, the same for every record.
   * @return 0 on success, a negative errno otherwise.
   */
  int (*init)(size_t len);
  /**
   * Store a heartbeat record.
   *
   * @param record Packed record.
   * @param len Record length in bytes, the same for every record.
   * @return 0 on success, a negative errno otherwise.
   */
  int (*store)(const void *record, size_t len);
};

/**
 * @brief Define a storage.
 *
 * @param _name Storage name, also its identifier.
 * @param _init Init function, or nullptr.
 * @param _store Store function.
 */
#define PBL_ANALYTICS_STORAGE_DEFINE(_name, _init, _store)                                       \
  static const struct pbl_analytics_storage _pbl_analytics_storage_##_name PBL_ITERABLE_SECTION( \
      const struct pbl_analytics_storage, analytics_st,                                          \
      #_name) = {.name = #_name, .init = (_init), .store = (_store)}

/** @} */
