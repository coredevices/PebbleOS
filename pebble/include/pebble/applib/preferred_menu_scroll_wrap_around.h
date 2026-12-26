/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

//! @addtogroup Preferences
//! @{

//! @return True if the user prefers menus to wrap between the first and last items.
//! Read this setting when handling scrolling. It does not change menu behavior automatically.
bool preferred_menu_scroll_wrap_around(void);

//! @} // end addtogroup Preferences
