/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#ifdef CONFIG_MODDABLE_XIP
// Call once after system_resource_init(), before app_manager_init() owns app RAM.
void moddable_xip_boot_install(void);
bool moddable_xip_is_valid(void);
#endif
