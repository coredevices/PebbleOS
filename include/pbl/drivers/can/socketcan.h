/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/can/driver.h>

/**
 * @defgroup drivers_can_socketcan SocketCAN
 * @ingroup drivers_can
 * @brief @ref drivers_can controller of a native build, on a Linux CAN interface.
 *
 * The controller joins the interface given with the @c -n option of the native build, as
 * @c vcan0, which other programs on the host share: a CANopen master, @c candump. Frames sent
 * reach them, and theirs reach it, through its acceptance filters, which are its own. The bit
 * rates are the interface's: those configured are only checked. Without an interface, the
 * controller is not ready.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_can pbl_can_socketcan;
/** @endcond */

/** @brief The SocketCAN controller. */
#define SOCKETCAN_CAN (&pbl_can_socketcan)

/** @} */
