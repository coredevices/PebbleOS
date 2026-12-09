/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/reboot_mode.h>
#include <pbl/kernel/reboot.h>
#include <pbl/util/size.h>

/**
 * @defgroup drivers_reboot_mode_driver Reboot mode drivers
 * @ingroup drivers_reboot_mode
 * @brief Interface for reboot mode drivers.
 *
 * A driver embeds a struct pbl_reboot_mode in its instance, sets it up with
 * PBL_REBOOT_MODE_STATE_DEFINE() and PBL_REBOOT_MODE_INIT(), registers its restart handler with
 * PBL_REBOOT_MODE_HANDLER_DEFINE(), and implements the struct pbl_reboot_mode_ops the class calls.
 * @{
 */

/** @brief Mode, from a @c mode-* devicetree property. */
struct pbl_reboot_mode_entry {
  /** Name. */
  const char *name;
  /** Magic number recorded for it, not 0. */
  uint32_t magic;
};

/** @brief Reboot mode driver operations. */
struct pbl_reboot_mode_ops {
  /** Read the recorded magic number, 0 if none. */
  int (*read)(const struct pbl_reboot_mode *rm, uint32_t *magic);
  /** Record a magic number, 0 to clear it. Called from any context. */
  int (*write)(const struct pbl_reboot_mode *rm, uint32_t magic);
};

/** @brief Reboot mode. */
struct pbl_reboot_mode {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_reboot_mode_ops *ops;
  /** Modes. */
  const struct pbl_reboot_mode_entry *modes;
  /** Number of @ref modes. */
  size_t num_modes;
  /** Magic number read when the device came up. */
  uint32_t *last;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_reboot_mode_class;
int pbl_reboot_mode_dev_init(const struct pbl_device *dev);
void pbl_reboot_mode_restart(enum pbl_sys_off_mode mode, void *user_data);
/** @endcond */

/**
 * @brief Define the class state of a reboot mode.
 *
 * @param sym Symbol of the instance.
 * @param ... Modes, as struct pbl_reboot_mode_entry initializers.
 */
#define PBL_REBOOT_MODE_STATE_DEFINE(sym, ...) \
  PBL_DEVICE_STATE_DEFINE(sym);                \
  static uint32_t sym##_reboot_mode_last;      \
  static const struct pbl_reboot_mode_entry sym##_reboot_mode_modes[] = {__VA_ARGS__}

/**
 * @brief Initialize a struct pbl_reboot_mode.
 *
 * @param sym Symbol of the instance, as passed to PBL_REBOOT_MODE_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_REBOOT_MODE_INIT(sym, _name, _parent, _ops)                         \
  {                                                                             \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_reboot_mode_dev_init, _parent, \
                                 &pbl_reboot_mode_class),                       \
    .ops = (_ops),                                                              \
    .modes = sym##_reboot_mode_modes,                                           \
    .num_modes = PBL_ARRAY_SIZE(sym##_reboot_mode_modes),                       \
    .last = &sym##_reboot_mode_last,                                            \
  }

/**
 * @brief Record the command of each restart in a reboot mode.
 *
 * Runs before the restart handlers of high priority, which may not return, as a core dump.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_REBOOT_MODE_HANDLER_DEFINE(sym)                                                     \
  PBL_SYS_OFF_HANDLER_DEFINE(sym##_reboot_mode, PBL_SYS_OFF_RESTART, PBL_SYS_OFF_PRIO_HIGH + 1, \
                             pbl_reboot_mode_restart, (void *)&(sym))

/** @} */
