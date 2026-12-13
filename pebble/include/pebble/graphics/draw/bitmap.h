/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/draw/gtypes.h>

//! @internal
//! graphics_draw_bitmap_in_rect_processed() for bitmaps of the current version only.
void graphics_draw_bitmap_in_rect_processed_internal(GContext *ctx, const GBitmap *bitmap,
                                                     const GRect *rect,
                                                     GBitmapProcessor *processor);

//! @internal
//! graphics_draw_rotated_bitmap() for bitmaps of the current version only.
void graphics_draw_rotated_bitmap_internal(GContext *ctx, const GBitmap *src, GPoint src_ic,
                                           int rotation, GPoint dest_ic);
