/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/draw/gtypes.h>

//! Draws @p bitmap in @p rect, clipping it if @p rect is smaller and tiling it if larger.
void graphics_draw_bitmap_in_rect(GContext *ctx, const GBitmap *bitmap, const GRect *rect);

//! graphics_draw_bitmap_in_rect() through an optional @p processor.
void graphics_draw_bitmap_in_rect_processed(GContext *ctx, const GBitmap *bitmap, const GRect *rect,
                                            GBitmapProcessor *processor);

//! Draws @p src rotated by @p rotation around @p src_ic, placing @p src_ic at @p dest_ic.
void graphics_draw_rotated_bitmap(GContext *ctx, const GBitmap *src, GPoint src_ic, int rotation,
                                  GPoint dest_ic);
