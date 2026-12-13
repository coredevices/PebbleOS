/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/app.h
//! What the graphics subsystem asks of the application about the running app.

#pragma once

#include <stdbool.h>

//! Whether the running app was built with the 2.x SDK, whose behaviour the subsystem keeps.
bool graphics_app_is_legacy2(void);
