/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/fonts/fonts.h>
#include <pebble/resource/resource.h>
#if !defined(SDK)
#include <font_resource_keys.auto.h>
#include <pebble/api/fonts.h>
#endif

//! @addtogroup Graphics
//! @{
//!   @addtogroup Fonts
//!   @{

//! @internal
//! firmware-only access version of fonts_load_custom_font
GFont fonts_load_custom_font_system(ResAppNum app_num, uint32_t resource_id);

//!   @} // end addtogroup Fonts
//! @} // end addtogroup Graphics
