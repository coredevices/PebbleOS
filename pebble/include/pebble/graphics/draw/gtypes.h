/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/gtypes.h
//!

#pragma once

#include <stdint.h>

#include <pbl/kernel/compiler.h>
#include <pbl/util/math.h>
#include <pbl/util/math_fixed.h>

#include <pebble/api/drawing.h>
#include <pebble/api/graphics_types.h>

//! @addtogroup Graphics
//! @{
//!   @addtogroup GraphicsTypes Graphics Types
//! \brief Basic graphics types (point, rect, size, color, bitmaps, etc.) and utility functions.
//!
//!   @{

typedef struct GContext GContext;

//! Color values.
typedef enum GColor2 {
  //! Represents black.
  GColor2Black = 0,
  //! Represents white.
  GColor2White = 1,
  //! Represents "clear" or transparent.
  GColor2Clear = ~0,
} GColor2;

//! @internal
//! 2-bit channel value of a GColor8; used to increase expressiveness for some internal routines.
typedef uint8_t GColor8Component;

//! @internal
//! The number of possible values of \ref GColor8Component
#define GCOLOR8_COMPONENT_NUM_VALUES (4)

//! Deprecated, doesn't check if both colors are invisible. Kept for backwards compatibility.
bool gcolor_equal__deprecated(GColor8 x, GColor8 y);

//! @internal
//! Returns true if the alpha channel of the given color is set to transparent.
bool gcolor_is_transparent(GColor8 color);

//! @internal
//! Returns GColorClear if gcolor_is_transparent and the passed color with .a=3 otherwise
GColor8 gcolor_closest_opaque(GColor8 color);

//! @internal
//! Returns Black, White or Clear depending on the luminance
GColor8 gcolor_get_bw(GColor8 color);

//! @internal
//! Returns Black, Dark Gray, Light Gray, White or Clear depending on the luminance
GColor8 gcolor_get_grayscale(GColor8 color);

//! This method inverts a color.
//! @param color The color to invert
//! @return The inverted color
GColor8 gcolor_invert(GColor8 color);

//! @internal
//! Returns true if the alpha channel of the given color is set to 0.
bool gcolor_is_invisible(GColor8 color);

//! @internal
//! Lookup table to map from a 6-bit color (GColor8.argb & 0b00111111) to a 2-bit luminance
//! Created in Photoshop by mapping the Pebble color palette to GColorBlack (0), GColorDarkGray (1),
//! GColorLightGray (2), and GColorWhite (3)
extern const GColor8Component g_color_luminance_lookup[];

//! @internal
//! Get the luminance of a color
static inline GColor8Component gcolor_get_luminance(GColor8 color) {
  return g_color_luminance_lookup[color.argb & 0b00111111];
}

//! @internal
// NOTE: This will be removed once alpha blending is fully supported.
GColor8 gcolor_blend(GColor8 src_color, GColor8 dest_color, uint8_t blending_factor);

//! @internal
// NOTE: This will be removed once alpha blending is fully supported.
GColor8 gcolor_alpha_blend(GColor8 src_color, GColor8 dest_color);

//! @internal
//! Initialize a lookup table for tinting with luminance based on the provided tint_color.
//! @note This function is extracted to optimize performing multiple lookups using the same tint
//! color via \ref gcolor_perform_lookup_using_color_luminance_and_multiply_alpha.
void gcolor_tint_luminance_lookup_table_init(GColor8 tint_color, GColor8 *lookup_table_out);

//! @internal
//! Lookup a color in the provided lookup_table using the luminance of the src_color and multiply
//! its alpha with the src_color's alpha to produce the result.
GColor8 gcolor_perform_lookup_using_color_luminance_and_multiply_alpha(
    GColor8 src_color, const GColor8 lookup_table[GCOLOR8_COMPONENT_NUM_VALUES]);

//! @internal
//! Tint the provided src_color using tint_color and the luminance of src_color, and then multiply
//! that color's alpha by the src_color's alpha to produce the result.
//! @note Calling this function is rather expensive because it initializes a lookup table for the
//! provided tint_color, so if you need to perform multiple lookups using the same tint_color you
//! should use \ref gcolor_tint_luminance_lookup_table_init to initialize the lookup table yourself
//! and then perform the lookups using
//! \ref gcolor_perform_lookup_using_color_luminance_and_multiply_alpha.
GColor8 gcolor_tint_using_luminance_and_multiply_alpha(GColor8 src_color, GColor8 tint_color);

//! @internal
//! Multiply the components of two GColor8 e.g. the alpha
GColor8Component gcolor_component_multiply(GColor8Component a, GColor8Component b);

//! @internal
//! Format of the bitmaps the drawing code draws into.
#if CONFIG_GRAPHICS_DRAW_FORMAT_8BIT_CIRCULAR
#define GBITMAP_DRAW_FORMAT GBitmapFormat8BitCircular
#elif CONFIG_GRAPHICS_DRAW_FORMAT_8BIT
#define GBITMAP_DRAW_FORMAT GBitmapFormat8Bit
#else
#define GBITMAP_DRAW_FORMAT GBitmapFormat1Bit
#endif

//! Given a 2-bit color, get the system-native 8-bit equivalent.
GColor8 get_native_color(GColor2 color);

GColor2 get_closest_gcolor2(GColor8 color);

#include <pebble/graphics/draw/gcolor_definitions.h>

//! Work-around for function pointer return type GPoint to avoid
//! tripping the pre-processor to use the equally named GPoint define
typedef GPoint GPointReturn;

//! A GPoint Comparator returns the Order in which (a, b) occurs
//! @return negative int for a descending value (a > b), positive for an ascending value (b > a),
//! 0 for equal
typedef int (*GPointComparator)(const GPoint *const a, const GPoint *const b, void *context);

//! @internal
static inline GPoint gpoint_scalar_lshift(const GPoint point, int8_t s) {
  return GPoint(point.x * (1 << s), point.y * (1 << s));
}

//! @internal
static inline GPoint gpoint_scalar_rshift(const GPoint point, int8_t s) {
  return GPoint(point.x >> s, point.y >> s);
}

//! @internal
//! Returns the negation of a GPoint
//! @note In some cases `gpoint_sub(GPointZero, ...)` uses less code space, please try both
//! @see gpoint_sub
static inline GPoint gpoint_neg(const GPoint a) {
  return GPoint(-a.x, -a.y);
}

//! @internal
//! Adds two GPoints together
//! @note In some cases \ref gpoint_add_eq uses less code space, please try both functions
//! @see gpoint_add_eq
static inline GPoint gpoint_add(const GPoint a, const GPoint b) {
  return GPoint(a.x + b.x, a.y + b.y);
}

//! @internal
//! Mutably adds a GPoint to the first
//! @note In some cases \ref gpoint_add uses less code space, please try both functions
//! @see gpoint_add
static inline void gpoint_add_eq(GPoint *a, const GPoint b) {
  a->x += b.x;
  a->y += b.y;
}

//! @internal
//! Subtracts a GPoint from another
//! @note In some cases \ref gpoint_sub_eq or \ref gpoint_neg uses less code space, please try all
//! methods that apply
//! @see gpoint_sub_eq
static inline GPoint gpoint_sub(const GPoint a, const GPoint b) {
  return GPoint(a.x - b.x, a.y - b.y);
}

//! @internal
//! Mutably subtracts a GPoint to the first
//! @note In some cases \ref gpoint_sub or \ref gpoint_neg uses less code space, please try all
//! methods that apply
//! @see gpoint_sub
static inline void gpoint_sub_eq(GPoint *a, const GPoint b) {
  a->x -= b.x;
  a->y -= b.y;
}

//! @internal
//! Calculates the distance squared between two GPoints
static inline uint32_t gpoint_distance_squared(GPoint a, GPoint b) {
  int32_t x = b.x - a.x;
  int32_t y = b.y - a.y;
  return x * x + y * y;
}

//! Sorts an array of gpoints using a given GPointComparator
//! @param points Array of points to sort
//! @param num_points Number of points in the array
//! @param comparator GPointComparator to compare the points with
//! @param context Callback context passed to the comparator
//! @param reverse false to maintain order, true to reverse the order
void gpoint_sort(GPoint *points, size_t num_points, GPointComparator comparator, void *context,
                 bool reverse);

#define GPOINT_PRECISE_MAX       0x2000 // 12 bit resolution
#define GPOINT_PRECISE_PRECISION FIXED_S16_3_PRECISION
#define GPOINT_PRECISE_FACTOR    FIXED_S16_3_FACTOR

//! Internal respresentation of a point
//! 1 bit for sign, 12 bits represent the coordinate, 3 bits represent the precision
//! Supports -4096.000 px to 4095.875 px resolution
typedef struct PBL_PACKED GPointPrecise {
  //! The x-coordinate.
  Fixed_S16_3 x;
  //! The y-coordinate.
  Fixed_S16_3 y;
} GPointPrecise;

//! Convenience macro to make a GPointPrecise.
#define GPointPrecise(x, y) ((GPointPrecise){{(x)}, {(y)}})

//! Convenience macro to convert from GPoint to GPointPrecise.
#define GPointPreciseFromGPoint(point)                                  \
  GPointPrecise((point.x % GPOINT_PRECISE_MAX) * GPOINT_PRECISE_FACTOR, \
                (point.y % GPOINT_PRECISE_MAX) * GPOINT_PRECISE_FACTOR)

//! Convenience macro to convert from GPointPrecise to GPoint.
#define GPointFromGPointPrecise(pointP)                  \
  GPoint(pointP.x.raw_value >> GPOINT_PRECISE_PRECISION, \
         pointP.y.raw_value >> GPOINT_PRECISE_PRECISION)

//! Tests whether 2 precise points are equal.
//! @param pointP_a Pointer to the first precise point
//! @param pointP_b Pointer to the second precise point
//! @return `true` if both points are equal, `false` if not.
bool gpointprecise_equal(const GPointPrecise *const pointP_a, const GPointPrecise *const pointP_b);

GPointPrecise gpointprecise_midpoint(const GPointPrecise a, const GPointPrecise b);

GPointPrecise gpointprecise_add(const GPointPrecise a, const GPointPrecise b);
GPointPrecise gpointprecise_sub(const GPointPrecise a, const GPointPrecise b);

//! Represents a vector in a 2-dimensional coordinate system.
typedef struct GVector {
  //! The x-coordinate of the vector.
  int16_t dx;
  //! The y-coordinate of the vector.
  int16_t dy;
} GVector;

#define GVector(dx, dy) ((GVector){(dx), (dy)})

#define GVECTOR_PRECISE_MAX       GPOINT_PRECISE_MAX
#define GVECTOR_PRECISE_PRECISION GPOINT_PRECISE_PRECISION

//! Represents a transformed vector in a 2-dimensional coordinate system.
typedef struct GVectorPrecise {
  //! The x-coordinate of the vector.
  Fixed_S16_3 dx;
  //! The y-coordinate of the vector.
  Fixed_S16_3 dy;
} GVectorPrecise;

//! Convenience macro to make a GVectorPrecise.
#define GVectorPrecise(dx, dy) ((GVectorPrecise){{(dx)}, {(dy)}})

//! Convenience macro to convert from GVector to GVectorPrecise.
#define GVectorPreciseFromGVector(vector)                                        \
  GVectorPrecise((vector.dx % GVECTOR_PRECISE_MAX) << GVECTOR_PRECISE_PRECISION, \
                 (vector.dy % GVECTOR_PRECISE_MAX) << GVECTOR_PRECISE_PRECISION)

//! Convenience macro to convert from GVectorPrecise to GVector.
#define GVectorFromGVectorPrecise(vectorP)                   \
  GVector(vectorP.dx.raw_value >> GVECTOR_PRECISE_PRECISION, \
          vectorP.dy.raw_value >> GVECTOR_PRECISE_PRECISION)

//! Tests whether 2 precise vectors are equal.
//! @param vectorP_a Pointer to the first precise vector
//! @param vectorP_b Pointer to the second precise vector
//! @return `true` if both vectors are equal, `false` if not.
bool gvectorprecise_equal(const GVectorPrecise *const vectorP_a,
                          const GVectorPrecise *const vectorP_b);

typedef struct GSizePrecise {
  Fixed_S16_3 w;
  Fixed_S16_3 h;
} GSizePrecise;

typedef struct GRectPrecise {
  GPointPrecise origin;
  GSizePrecise size;
} GRectPrecise;

static inline Fixed_S16_3 grect_precise_get_max_x(const GRectPrecise *rect) {
  return (Fixed_S16_3){.raw_value = rect->origin.x.raw_value + rect->size.w.raw_value};
}

static inline Fixed_S16_3 grect_precise_get_max_y(const GRectPrecise *rect) {
  return (Fixed_S16_3){.raw_value = rect->origin.y.raw_value + rect->size.h.raw_value};
}

void grect_precise_standardize(GRectPrecise *rect);

//! @internal
//! Work-around for function pointer return type GSize to avoid
//! tripping the pre-processor to use the equally named GSize define
typedef GSize GSizeReturn;

//! @internal
//! Adds two GSizes together
//! @note In some cases \ref gsize_add_eq uses less code space, please try both functions
//! @see gsize_add_eq
static inline GSize gsize_add(const GSize a, const GSize b) {
  return GSize(a.w + b.w, a.h + b.h);
}

//! @internal
//! Mutably adds a GSize to the first
//! @note In some cases \ref gsize_add uses less code space, please try both functions
//! @see gsize_add
static inline void gsize_add_eq(GSize *a, const GSize b) {
  a->w += b.w;
  a->h += b.h;
}

//! @internal
//! Mutably subtracts a GSize from the first
static inline void gsize_sub_eq(GSize *a, const GSize b) {
  a->w -= b.w;
  a->h -= b.h;
}

//! @internal
static inline GSize gsize_scalar_lshift(const GSize size, int8_t s) {
  return GSize(size.w << s, size.h << s);
}

//! @internal
static inline GSize gsize_scalar_rshift(const GSize size, int8_t s) {
  return GSize(size.w >> s, size.h >> s);
}

//! Work-around for function pointer return type GRect to avoid
//! tripping the pre-processor to use the equally named GRect define
typedef GRect GRectReturn;

#define GRECT_PRINTF_FORMAT            "{ %" PRId16 ", %" PRId16 " } { %" PRId16 ", %" PRId16 " }"
#define GRECT_PRINTF_FORMAT_EXPLODE(r) (r).origin.x, (r).origin.y, (r).size.w, (r).size.h

//! @internal
static inline GRect grect_scalar_lshift(const GRect rect, int8_t s) {
  return (GRect){
    .origin.x = rect.origin.x * (1 << s),
    .origin.y = rect.origin.y * (1 << s),
    .size.w = rect.size.w * (1 << s),
    .size.h = rect.size.h * (1 << s),
  };
}

//! @internal
static inline GRect grect_scalar_rshift(const GRect rect, int8_t s) {
  return (GRect){
    .origin.x = rect.origin.x >> s,
    .origin.y = rect.origin.y >> s,
    .size.w = rect.size.w >> s,
    .size.h = rect.size.h >> s,
  };
}

//! @internal
//! Resizes a GPoint from one GSize to another
static inline GPoint gpoint_scale_by_gsize(GPoint point, GSize from, GSize to) {
  return GPoint((from.w != 0) ? (((int32_t)point.x * to.w) / from.w) : 0,
                (from.h != 0) ? (((int32_t)point.y * to.h) / from.h) : 0);
}

//! @internal
//! Expands a GRect in all directions by a given length
static inline GRect grect_scalar_expand(GRect box, int16_t x) {
  return GRect(box.origin.x - x, box.origin.y - x, box.size.w + 2 * x, box.size.h + 2 * x);
}

//! Calculate the smallest rectangle that contains both r1 and r2.
GRect grect_union(const GRect *r1, const GRect *r2);

//! @internal
//! Returns a rectangle that is smaller or larger than the source rectangle,
//! with the same center point.
//! @note The rectangle is standardized and then the inset parameters are applied.
//! If the resulting rectangle would have a negative height or width, a GRectZero is returned.
GRect grect_inset_internal(GRect rect, int16_t dx, int16_t dy);

//! Convenience function to compute the max x-coordinate of a given rectangle.
//! @param rect The rectangle for which to calculate the max x-coordinate.
//! @return The max x-coordinate of the rect
static inline int16_t grect_get_max_x(const GRect *rect) {
  return rect->origin.x + rect->size.w;
}

//! Convenience function to compute the max y-coordinate of a given rectangle.
//! @internal
//! @param rect The rectangle for which to calculate the max y-coordinate.
//! @return The max y-coordinate of the rect
static inline int16_t grect_get_max_y(const GRect *rect) {
  return rect->origin.y + rect->size.h;
}

//! @internal
//! Convenience function to return the length of the longest side of a rect
static inline int16_t grect_longest_side(const GRect rect) {
  return PBL_MAX(PBL_ABS(rect.size.w), PBL_ABS(rect.size.h));
}

//! @internal
//! Convenience function to return the length of the shortest side of a rect
static inline int16_t grect_shortest_side(const GRect rect) {
  return PBL_MIN(PBL_ABS(rect.size.w), PBL_ABS(rect.size.h));
}

//! @internal
//! GBoxModel represents a box model using a minimal amount of values, a width and height for the
//! size changes to the base entity size and offset for the change in position not affecting the
//! positioning or box model of any other box.
typedef struct GBoxModel {
  //! Offset relatively positions the box without affecting the layout of other boxes. The offset
  //! can be used in combination with margin to achieve top-left or all-side margins.
  GPoint offset;
  //! Margin affects the size of the box, increasing size if positive and decreasing if negative.
  //! Parent boxes will treat the size of a box as the raw size plus the margin. Used alone, it
  //! adjusts the bottom-right margin, causing extra space to be between this box and boxes to the
  //! bottom and/or right.
  GSize margin;
} GBoxModel;

//! GBitmap implementation supported up to the end of 2.x
#define GBITMAP_VERSION_0 0
//! GBitmap Version 1:
//!  - .format:3 field in .info_flags
//!  - .is_palette_heap_allocated:1 in .info_flags
//!  - .palette support
//!  - 32 bits of padding at end
#define GBITMAP_VERSION_1       1
#define GBITMAP_VERSION_CURRENT GBITMAP_VERSION_1

typedef struct PBL_PACKED GBitmapLegacy2 {
  //! Pointer to the address where the image data lives
  void *addr;
  //! @note The number of bytes per row may have restrictions depending on the format:
  //! - \ref GBitmapFormat1Bit "GBitmapFormat1Bit": Must be a multiple of 4 (eg. word-padded)
  //! - All palettized formats must have byte-aligned rows.
  //! Also, the following should (naturally) be true: `(row_size_bytes * 8 >= bounds.w)`
  uint16_t row_size_bytes;

  //! Private attributes used by the system.
  //! @internal
  //! This union is here to make it easy to copy in a full uint16_t of flags from the binary format
  union {
    //! Bitfields of metadata flags.
    uint16_t info_flags;

    struct {
      //! Is .addr heap allocated? Do we need to free .addr in gbitmap_deinit?
      bool is_heap_allocated : 1;
      uint16_t reserved : 11;
      //! Version of bitmap structure and image data.
      uint16_t version : 4;
    };
  };

  //! The box of bits that the `addr` field is pointing to, that contains
  //! the actual image data to use. Note that this may be a subsection of the
  //! data with padding on all sides.
  GRect bounds;
} GBitmapLegacy2;

//! @internal
//! data type that's used to store row data infos in a space-efficient manner
typedef struct {
  uint32_t offset; // uint32_t needed for rectangular framebuffers > 65535 bytes
  uint16_t min_x;
  uint16_t max_x;
} GBitmapDataRowInfoInternal;

typedef struct BitmapInfo {
  //! Is .addr heap allocated? Do we need to free .addr in gbitmap_deinit?
  bool is_bitmap_heap_allocated : 1;

  GBitmapFormat format : 3;

  bool is_palette_heap_allocated : 1;

  uint16_t reserved : 7;
  //! Version of bitmap structure and image data.
  uint8_t version : 4;
} BitmapInfo;

typedef struct GBitmap {
  //! Pointer to the address where the image data lives
  void *addr;
  //! @note The number of bytes per row may have restrictions depending on the format:
  //! - \ref GBitmapFormat1Bit "GBitmapFormat1Bit": Must be a multiple of 4 (eg. word-padded)
  //! - All palettized formats must have byte-aligned rows.
  //! Also, the following should (naturally) be true: `(row_size_bytes * 8 >= bounds.w)`
  //! 0, if bitmap has a variable row size (GBitmapFormat8BitCircular)
  uint16_t row_size_bytes;

  //! Private attributes used by the system.
  //! @internal
  //! This union is here to make it easy to copy in a full uint16_t of flags from the binary format
  union {
    //! Bitfields of metadata flags.
    uint16_t info_flags;
    BitmapInfo info;
  };

  //! The box of bits that the `addr` field is pointing to, that contains
  //! the actual image data to use. Note that this may be a subsection of the
  //! data with padding on all sides.
  GRect bounds;

  union {
    //! If the format field indicates a Palletized bitmap format, this palette must point to a
    //! palette of the appropriate size.
    //! Example, \ref GBitmapFormat4BitPalette must have room for at least 2^4 = 16 GColors.
    GColor *palette;

    //! On GBitmapFormat8BitCircular, this points to a circular_map that's addressed according to
    //! .bounds (so it must consist of at least .bounds.origin.y + .bounds.size.h entries), or is
    //! nullptr for rows laid out as the display's.
    const GBitmapDataRowInfoInternal *data_row_infos;
  };

  //! Pad GBitmap to give some space for future expansion.
  int32_t padding;
} GBitmap;

typedef struct GBitmapProcessor GBitmapProcessor;

//! Callback for the user to modify the GContext, replace the bitmap to be drawn, modify the
//! rectangle the bitmap will be drawn in, or do any other drawing before the bitmap is drawn to the
//! screen. Any changes to the GContext must be reversed and any new bitmap created should be
//! destroyed in the companion `GBitmapProcessorPostFunc` function.
//! @param processor GBitmapProcessor that is currently being used
//! @param ctx GContext that will be used to draw the bitmap
//! @param bitmap_to_use Pointer to the GBitmap that will be drawn (can be overwritten)
//! @param global_grect_to_use GRect in global screen coordinate space in which the bitmap will be
//! drawn
typedef void (*GBitmapProcessorPreFunc)(GBitmapProcessor *processor, GContext *ctx,
                                        const GBitmap **bitmap_to_use, GRect *global_grect_to_use);

//! Callback for the user to restore any changed state in the GContext, destroy any swapped bitmap,
//! or do any other drawing after the bitmap has been drawn to the screen.
//! @param processor GBitmapProcessor that is currently being used
//! @param ctx GContext that was used to draw the bitmap
//! @param bitmap_used GBitmap drawn (or attempted to be drawn), must be casted to non-const to
//! be destroyed (if applicable)
//! @param global_clipped_grect_used Clipped GRect in global screen coordinate space in which the
//! bitmap was drawn (test for `!grect_is_empty(*rect)` to check if the bitmap was actually drawn)
typedef void (*GBitmapProcessorPostFunc)(GBitmapProcessor *processor, GContext *ctx,
                                         const GBitmap *bitmap_used,
                                         const GRect *global_clipped_grect_used);

//! @internal
//! Clients can "subclass" this struct to provide additional data to the processor's functions
typedef struct GBitmapProcessor {
  //! Called before the bitmap is drawn
  GBitmapProcessorPreFunc pre;
  //! Called after the bitmap is drawn
  GBitmapProcessorPostFunc post;
} GBitmapProcessor;

//! @internal
uint8_t gbitmap_get_bits_per_pixel(GBitmapFormat format);

//! @internal
void gbitmap_init_with_data(GBitmap *bitmap, const uint8_t *data);

//! @internal
uint16_t gbitmap_format_get_row_size_bytes(int16_t width, GBitmapFormat format);

//! @internal
void gbitmap_init_as_sub_bitmap(GBitmap *sub_bitmap, const GBitmap *base_bitmap, GRect sub_rect);

//! @internal
//! Deinitialize a bitmap structure. This must be called for every bitmap that's been created with
//! gbitmap_init_*
void gbitmap_deinit(GBitmap *bitmap);

#if defined(PUBLIC_SDK)
//! Values to specify how the source image should be composited onto the destination image.
//!
//! ![](compops.png)
//! Contrived example of how the different compositing modes affect drawing.
//! Often, the "destination image" is the render buffer and thus contains the image of
//! what has been drawn before or "underneath".
//!
//! For color displays, only two compositing modes are supported, \ref GCompOpAssign and
//! \ref GCompOpSet. The behavior of other compositing modes are undefined and may change in the
//! future. Transparency can be achieved using \ref GCompOpSet and requires pixel values with alpha
//! value .a < 3.
//! @see \ref bitmap_layer_set_compositing_mode()
//! @see \ref graphics_context_set_compositing_mode()
//! @see \ref graphics_draw_bitmap_in_rect()
//! @see \ref graphics_draw_rotated_bitmap()
typedef enum {
  //! Assign the pixel values of the source image to the destination pixels,
  //! effectively replacing the previous values for those pixels. For color displays, when drawing
  //! a palettized or 8-bit \ref GBitmap image, the opacity value is ignored.
  GCompOpAssign,
  //! Assign the **inverted** pixel values of the source image to the destination pixels,
  //! effectively replacing the previous values for those pixels.
  //! @note For bitmaps with a format different from GBitmapFormat1Bit, this mode is not supported
  //!     and the resulting behavior is undefined.
  GCompOpAssignInverted,
  //! Use the boolean operator `OR` to composite the source and destination pixels.
  //! The visual result of this compositing mode is the source's white pixels
  //! are painted onto the destination and the source's black pixels are treated
  //! as clear.
  //! @note For bitmaps with a format different from GBitmapFormat1Bit, this mode is not supported
  //!     and the resulting behavior is undefined.
  GCompOpOr,
  //! Use the boolean operator `AND` to composite the source and destination pixels.
  //! The visual result of this compositing mode is the source's black pixels
  //! are painted onto the destination and the source's white pixels are treated
  //! as clear.
  //! @note For bitmaps with a format different from GBitmapFormat1Bit, this mode is not supported
  //!     and the resulting behavior is undefined.
  GCompOpAnd,
  //! Clears the bits in the destination image, using the source image as mask.
  //! The visual result of this compositing mode is that for the parts where the source image is
  //! white, the destination image will be painted black. Other parts will be left untouched.
  //! @note For bitmaps with a format different from GBitmapFormat1Bit, this mode is not supported
  //!     and the resulting behavior is undefined.
  GCompOpClear,
  //! Sets the bits in the destination image, using the source image as mask.
  //! This mode is required to apply any transparency of your bitmap.
  //! @note For bitmaps of the format GBitmapFormat1Bit, the visual result of this compositing
  //!   mode is that for the parts where the source image is black, the destination image will be
  //!   painted white. Other parts will be left untouched.
  GCompOpSet,
} GCompOp;
#else
//! Values to specify how the source image should be composited onto the destination image.
//!
//! ![](compops.png)
//! Contrived example of how the different compositing modes affect drawing.
//! Often, the "destination image" is the render buffer and thus contains the image of
//! what has been drawn before or "underneath".
//!
//! For color displays, only two compositing modes are supported, \ref GCompOpAssign and
//! \ref GCompOpSet. The behavior of other compositing modes are undefined and may change in the
//! future. Transparency can be achieved using \ref GCompOpSet and requires pixel values with alpha
//! value .a < 3.
//! @see \ref bitmap_layer_set_compositing_mode()
//! @see \ref graphics_context_set_compositing_mode()
//! @see \ref graphics_draw_bitmap_in_rect()
//! @see \ref graphics_draw_rotated_bitmap()
typedef enum {
  //! Assign the pixel values of the source image to the destination pixels,
  //! effectively replacing the previous values for those pixels. For color displays, when drawing
  //! a palettized or 8-bit \ref GBitmap image, the opacity value is ignored.
  GCompOpAssign,
  //! Assign the **inverted** pixel values of the source image to the destination pixels,
  //! effectively replacing the previous values for those pixels.
  //! @note For bitmaps with a format different from GBitmapFormat1Bit, this mode is not supported
  //!     and the resulting behavior is undefined.
  GCompOpAssignInverted,
  //! Use the boolean operator `OR` to composite the source and destination pixels.
  //! The visual result of this compositing mode is the source's white pixels
  //! are painted onto the destination and the source's black pixels are treated
  //! as clear.
  //! @note For bitmaps with a format different from GBitmapFormat1Bit, this mode is not supported
  //!     and the resulting behavior is undefined.
  GCompOpOr,
  //! Use the boolean operator `AND` to composite the source and destination pixels.
  //! The visual result of this compositing mode is the source's black pixels
  //! are painted onto the destination and the source's white pixels are treated
  //! as clear.
  //! @note For bitmaps with a format different from GBitmapFormat1Bit, this mode is not supported
  //!     and the resulting behavior is undefined.
  GCompOpAnd,
  //! Clears the bits in the destination image, using the source image as mask.
  //! The visual result of this compositing mode is that for the parts where the source image is
  //! white, the destination image will be painted black. Other parts will be left untouched.
  //! @note For bitmaps with a format different from GBitmapFormat1Bit, this mode is not supported
  //!     and the resulting behavior is undefined.
  GCompOpClear,
  //! Sets the bits in the destination image, using the source image as mask.
  //! This mode is required to apply any transparency of your bitmap.
  //! @note For bitmaps of the format GBitmapFormat1Bit, the visual result of this compositing
  //!   mode is that for the parts where the source image is black, the destination image will be
  //!   painted white. Other parts will be left untouched.
  GCompOpSet,
  //! Sets the bits in the destination image to the tint color using the source image for
  //! transparency. For GBitmapFormat1Bit, the visual result of this compositing mode is that for
  //! the parts where the source image is black, the destination image will be painted the tint
  //! color. Other parts will be left untouched.
  //! For any other bitmap format, the destination will colored with the tint color and the
  //! source image's transparency.
  GCompOpTint,
  //! Sets the bits in the destination image to a value in the linear range from the tint color to
  //! the inverse of the tint color based on the luminance of the source image while preserving the
  //! transparency of the tint color.
  //! For GBitmapFormat1Bit, the visual result is identical to that when using GCompOpTint.
  GCompOpTintLuminance
} GCompOp;
#endif

//!   @} // end addtogroup GraphicsTypes

//! @} // end addtogroup Graphics

typedef void (*GDrawRawAssignHorizontalLineFunc)(GContext *ctx, int16_t y, Fixed_S16_3 x1,
                                                 Fixed_S16_3 x2, GColor color);

typedef void (*GDrawRawAssignVerticalLineFunc)(GContext *ctx, int16_t x, Fixed_S16_3 y1,
                                               Fixed_S16_3 y2, GColor color);

typedef void (*GDrawRawBlendHorizontalLineFunc)(GContext *ctx, int16_t y, int16_t x1, int16_t x2,
                                                GColor color);

typedef void (*GDrawRawBlendVerticalLineFunc)(GContext *ctx, int16_t x, int16_t y1, int16_t y2,
                                              GColor color);

typedef void (*GDrawRawAssignHorizontalLineDeltaFunc)(GContext *ctx, int16_t y, Fixed_S16_3 x1,
                                                      Fixed_S16_3 x2, int16_t left_aa_offset,
                                                      int16_t right_aa_offset,
                                                      int16_t clip_box_min_x,
                                                      int16_t clip_box_max_x, GColor color);

typedef struct {
  GDrawRawAssignHorizontalLineFunc assign_horizontal_line;
  GDrawRawAssignVerticalLineFunc assign_vertical_line;
  GDrawRawBlendHorizontalLineFunc blend_horizontal_line;
  GDrawRawAssignHorizontalLineDeltaFunc assign_horizontal_line_delta;
  GDrawRawBlendVerticalLineFunc blend_vertical_line;
} GDrawRawImplementation;

typedef struct GDrawMask GDrawMask;

//! @internal
//! Data structure that contains all kinds of drawing parameters, like the clipping box,
//! the drawing box, stroke, fill and text colors and bitmap compositing mode.
typedef struct {
  //! The box relative to bitmap's bounds, that graphics functions MUST use to clip what they draw
  GRect clip_box;
  //! The box relative to bitmap's bounds, that graphics functions MUST use as their coordinate
  //! space
  GRect drawing_box;
  //! Line drawing functions MUST use this as line color
  GColor stroke_color;
  //! Fill drawing functions MUST use this as fill color
  GColor fill_color;
  //! Text drawing functions MUST use this as text color
  GColor text_color;
  //! This color MUST be used as the tint color when using the drawing functions
  //! \ref graphics_draw_bitmap_in_rect and \ref graphics_draw_rotated_bitmap
  //! on Basalt with the compositing mode as GCompOpOr.
  GColor tint_color;
  //! Bitmap compositing functions MUST use this as the compositing mode
  GCompOp compositing_mode : 3;
#if CONFIG_GRAPHICS_DRAW_FORMAT_8BIT
  //! Antialiasing stroke enabled or not; default value is false
  bool antialiased : 1;
#endif
  //! When true, text rendering routines will try to avoid orphans
  //! This will be enabled for every non-external app in graphics_context_init()
  bool avoid_text_orphans : 1;
  //! Stroke width applied to drawing routines; default value is 1; accepted range 1..255
  uint8_t stroke_width;
  //! Struct of raw drawing function pointers; default value is g_default_draw_implementation
  const GDrawRawImplementation *draw_implementation;
} GDrawState;

//! @internal
//! Internal representation of a transformation matrix coefficient
typedef Fixed_S32_16 GTransformNumber;

//! @internal
//! Data structure that contains the internal representation of a 3x3 transformation matrix
//! The transformation matrix will be expressed as follows:
//! [ a  b  0 ]
//! [ c  d  0 ]
//! [ tx ty 1 ]
//! However, internally we do not need to store the last row since we only support two
//! dimensions (x,y). Thus the last row is omitted from the internal storage.
//! Data values are in 16.16 fixed point representation
typedef struct PBL_PACKED GTransform {
  GTransformNumber a;
  GTransformNumber b;
  GTransformNumber c;
  GTransformNumber d;
  GTransformNumber tx;
  GTransformNumber ty;
} GTransform;

//! Work-around for function pointer return type GTransform to avoid
//! tripping the pre-processor to use the equally named GTransform define
typedef GTransform GTransformReturn;

//! @internal
//! Converts a GPoint from local drawing coordinates to global coordinates.
GPoint gpoint_to_global_coordinates(const GPoint point, GContext *ctx);

//! @internal
//! Converts a GPoint from global coordinates to local drawing coordinates.
GPoint gpoint_to_local_coordinates(const GPoint point, GContext *ctx);

//! @internal
//! Converts a GRect from local drawing coordinates to global coordinates.
//! The GRect size is unmodified. Use the gpoint version if size is not needed.
GRect grect_to_global_coordinates(const GRect rect, GContext *ctx);

//! @internal
//! Converts a GRect from global coordinates to local drawing coordinates.
//! The GRect size is unmodified. Use the gpoint version if size is not needed.
GRect grect_to_local_coordinates(const GRect rect, GContext *ctx);

//! @internal
//! Returns true if the two GRects overlap at all.
bool grect_overlaps_grect(const GRect *r1, const GRect *r2);

//! @internal
uint8_t gbitmap_get_palette_size(GBitmapFormat format);

//! @internal
//! Format of a bitmap as stored, without the compatibility rules of gbitmap_get_format().
GBitmapFormat gbitmap_get_format_raw(const GBitmap *bitmap);

//! @internal
bool gbitmap_format_is_supported(GSize size, GBitmapFormat format);

//! @internal
bool gbitmap_format_is_palettized(GBitmapFormat format);

//! @internal
//! Allocates zeroed pixel data of the given size and format, and sets up the bitmap for it.
bool gbitmap_alloc_data(GBitmap *bitmap, GSize size, GBitmapFormat format);

//! @internal
//! Allocates a zeroed palette for the format of the bitmap.
bool gbitmap_alloc_palette(GBitmap *bitmap);

//! @internal
typedef struct GRange {
  int16_t origin;
  int16_t size;
} GRange;

//! @internal
typedef struct GRangeHorizontal {
  int16_t origin_x;
  int16_t size_w;
} GRangeHorizontal;

//! @internal
typedef struct GRangeVertical {
  int16_t origin_y;
  int16_t size_h;
} GRangeVertical;

//! @internal
void grange_clip(GRange *range_to_clip, const GRange *const range_clipper);
