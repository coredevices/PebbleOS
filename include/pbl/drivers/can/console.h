/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/can/driver.h>

/**
 * @defgroup drivers_can_console Console
 * @ingroup drivers_can
 * @brief @ref drivers_can controller on the console, for a host to reach a CAN stack over it.
 *
 * The frames the controller sends travel to the host on console frame channel
 * @c C, and those the host sends on it are received, through its
 * acceptance filters. A console frame carries as many CAN frames as fit, each as its flags, its
 * length, its identifier, little-endian, and its data. Nothing is lost on the device's way out;
 * a host frame is dropped while the previous one is handled, as on a bus. Bit rates are only
 * checked.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_can pbl_can_console;
/** @endcond */

/** @brief The console CAN controller. */
#define CONSOLE_CAN (&pbl_can_console)

/** @} */
