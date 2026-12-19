/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/api/drawing.h>
#include <pebble/applib/graphics/bitmap.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/graphics/draw/graphics.h>

//! @addtogroup Graphics
//! @{

//! @addtogroup Drawing
//! @{

GBitmap *graphics_capture_frame_buffer_2bit(GContext *ctx);

//! @}

//! @}
