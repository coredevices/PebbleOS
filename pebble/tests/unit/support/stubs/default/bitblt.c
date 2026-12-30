/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/applib/graphics/gtypes.h>

PBL_WEAK void bitblt_bitmap_into_bitmap(GBitmap *dest_bitmap, const GBitmap *src_bitmap,
                                        GPoint dest_offset, GCompOp compositing_mode,
                                        GColor tint_color) {
}

PBL_WEAK void bitblt_bitmap_into_bitmap_tiled(GBitmap *dest_bitmap, const GBitmap *src_bitmap,
                                              GRect dest_rect, GPoint src_origin_offset,
                                              GCompOp compositing_mode, GColor8 tint_color) {
}
