/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/device.h>

/**
 * @defgroup drivers_mfd Multi-function devices
 * @ingroup drivers
 * @brief Cores of the chips that bundle several functions, each a child device in its own class.
 * @{
 */

/** @brief Class of the devices. */
extern const struct pbl_device_class pbl_mfd_class;

/** @} */
