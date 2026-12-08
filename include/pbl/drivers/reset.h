/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_reset Reset
 * @ingroup drivers
 * @brief Reset controller class.
 *
 * A reset controller is a struct pbl_reset_controller device driving a set of reset lines, each
 * identified by a provider-specific number defined in the controller header.
 * A consumer holds a struct pbl_reset naming the controller and line, and lists the controller
 * among its device dependencies:
 *
 * @code{.c}
 * static const struct pbl_reset s_rst = PBL_RESET(SF32LB_HPSYS_RCC_RESET, SF32LB52_HPSYS_RST_TRNG);
 *
 * pbl_reset_reset(&s_rst);
 * @endcode
 *
 * A line may be absent, PBL_RESET_NONE, for a consumer whose reset is optional: the calls on it do
 * nothing and return 0.
 * @{
 */

struct pbl_reset_controller;

/** @brief A reset line, as used by a consumer. */
struct pbl_reset {
  /** Controller. */
  const struct pbl_reset_controller *ctrl;
  /** Line number on the controller. */
  uint32_t id;
};

/**
 * @brief Initializer for a struct pbl_reset.
 *
 * @param _ctrl Reset controller.
 * @param _id Line number, from the controller's binding header.
 */
#define PBL_RESET(_ctrl, _id) {.ctrl = (_ctrl), .id = (_id)}

/** @brief Initializer for a struct pbl_reset without a line. */
#define PBL_RESET_NONE PBL_RESET(nullptr, 0)

/**
 * @brief Check whether a reset reference has a line.
 *
 * @param rst Reset line.
 * @return false for @ref PBL_RESET_NONE.
 */
static inline bool pbl_reset_is_connected(const struct pbl_reset *rst) {
  return rst->ctrl != nullptr;
}

/**
 * @brief Bring up the controller of a reset line, for a user that runs before the devices are
 * initialized.
 *
 * @param rst Reset line.
 * @return 0, or @c -ENODEV if the controller failed to come up.
 */
int pbl_reset_init(const struct pbl_reset *rst);

/**
 * @brief Put a line in reset.
 *
 * @param rst Reset line.
 * @return 0 or a negative errno.
 */
int pbl_reset_assert(const struct pbl_reset *rst);

/**
 * @brief Take a line out of reset.
 *
 * @param rst Reset line.
 * @return 0 or a negative errno.
 */
int pbl_reset_deassert(const struct pbl_reset *rst);

/**
 * @brief Pulse a line: assert then deassert it.
 *
 * @param rst Reset line.
 * @return 0 or a negative errno.
 */
int pbl_reset_reset(const struct pbl_reset *rst);

/** @} */
