/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/ui/text_layer.h>

//! @addtogroup UI
//! @{
//!   @addtogroup Layer Layers
//!   @{
//!     @addtogroup TextLayer
//!     @{

//! Calculates the size occupied by the current text of the TextLayer
//! @param text_layer the TextLayer for which to calculate the text's size
//! @return The size occupied by the current text of the TextLayer
GSize app_text_layer_get_content_size(TextLayer *text_layer);

//!     @} // end addtogroup TextLayer
//!   @} // end addtogroup Layer
//! @} // end addtogroup UI
