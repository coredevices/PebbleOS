/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//! @addtogroup Foundation
//! @{

//! @addtogroup Internationalization
//! \brief Internationalization & Localization APIs
//!
//! @{

#if defined(PBL_SDK_HEADERS)

//! Get the ISO locale name for the language currently set on the watch
//! @return A string containing the ISO locale name (e.g. "fr", "en_US", ...)
//! @note It is possible for the locale to change while your app is running.
//! And thus, two calls to i18n_get_system_locale may return different values.
const char *i18n_get_system_locale(void);

#endif // PBL_SDK_HEADERS

//! @} // group Internationalization

//! @} // group Foundation
