/* SPDX-FileCopyrightText: 2026 Scott Anderson */
/* SPDX-License-Identifier: Apache-2.0 */

#include "screen_grid.h"

#include <pbl_test.h>

#include <pebble/graphics/fonts/fonts.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/text.h>
#include <font_resource_keys.auto.h>
#include <pbl/util/math.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCREEN_GRID_PADDING 5
#define SCREEN_GRID_ONE_BIT PBL_IF_COLOR_ELSE(false, true)
#define SCREEN_GRID_BACKGROUND PBL_IF_COLOR_ELSE(GColorShockingPinkARGB8, 0)

//! Defined by graphics/util.h, which the test includes
bool gbitmap_pbi_eq(GBitmap *bmp, const char *filename);

static const char *const s_screen_grid_size_names[NumPreferredContentSizes] = {
  [PreferredContentSizeSmall] = "Small",
  [PreferredContentSizeMedium] = "Medium",
  [PreferredContentSizeLarge] = "Large",
  [PreferredContentSizeExtraLarge] = "Extra Large",
};

void screen_grid_init(ScreenGrid *grid, unsigned int num_rows) {
  pbl_test_assert(num_rows <= SCREEN_GRID_MAX_ROWS);
  *grid = (ScreenGrid){
    .first_size = PBL_MAX(PreferredContentSizeDefault - 1, PreferredContentSizeSmall),
    .last_size = PBL_MIN(PreferredContentSizeDefault + 1, PreferredContentSizeExtraLarge),
    .num_rows = num_rows,
  };
}

void screen_grid_init_frames(ScreenGrid *grid) {
  screen_grid_init(grid, 2);
  grid->frames = true;
}

static uint8_t *prv_screen_grid_blank(void) {
  uint8_t *pixels = malloc(PBL_DISPLAY_WIDTH * PBL_DISPLAY_HEIGHT);
  memset(pixels, SCREEN_GRID_BACKGROUND, PBL_DISPLAY_WIDTH * PBL_DISPLAY_HEIGHT);
  return pixels;
}

//! True if the second row screen at size is the same as the first
static bool prv_screen_grid_is_still(const ScreenGrid *grid, unsigned int row,
                                     PreferredContentSize size) {
  return grid->frames && (row == 1) &&
         !memcmp(grid->rendered[0][size], grid->rendered[1][size], PBL_DISPLAY_WIDTH * PBL_DISPLAY_HEIGHT);
}

static uint8_t *prv_screen_grid_read(const GBitmap *screen) {
  uint8_t *pixels = prv_screen_grid_blank();
  for (int16_t y = 0; y < PBL_DISPLAY_HEIGHT; y++) {
    const GBitmapDataRowInfo row = gbitmap_get_data_row_info(screen, y);
    for (int16_t x = row.min_x; x <= row.max_x; x++) {
      pixels[y * PBL_DISPLAY_WIDTH + x] =
          SCREEN_GRID_ONE_BIT ? ((row.data[x / 8] >> (x % 8)) & 1) : row.data[x];
    }
  }
  return pixels;
}

//! Labels the screen in ctx with the size it repeats
static void prv_screen_grid_draw_same_as(GContext *ctx, PreferredContentSize size) {
  const GDrawState saved = graphics_context_get_drawing_state(ctx);
  graphics_context_set_default_drawing_state(ctx, GContextInitializationMode_System);
  const GRect label = GRect(10, PBL_DISPLAY_HEIGHT / 2 - 28, PBL_DISPLAY_WIDTH - 20, 60);
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, &label);
  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_draw_rect(ctx, &label);
  char text[32];
  snprintf(text, sizeof(text), "Same as\n%s", s_screen_grid_size_names[size]);
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, text, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                     GRect(0, PBL_DISPLAY_HEIGHT / 2 - 30, PBL_DISPLAY_WIDTH, 60), GTextOverflowModeWordWrap,
                     GTextAlignmentCenter, NULL);
  graphics_context_set_drawing_state(ctx, saved);
}

void screen_grid_add(ScreenGrid *grid, GContext *ctx, PreferredContentSize size,
                     unsigned int row) {
  pbl_test_assert(size >= grid->first_size && size <= grid->last_size && row < grid->num_rows &&
            !grid->rendered[row][size]);
  pbl_test_assert(!grid->frames || row == 0 || grid->rendered[0][size]);
  grid->rendered[row][size] = prv_screen_grid_read(&ctx->dest_bitmap);
  if (prv_screen_grid_is_still(grid, row, size)) {
    grid->shown[row][size] = prv_screen_grid_blank();
    return;
  }
  for (PreferredContentSize earlier = grid->first_size; earlier < size; earlier++) {
    if (prv_screen_grid_is_still(grid, row, earlier)) {
      continue;
    }
    if (!memcmp(grid->rendered[row][earlier], grid->rendered[row][size], PBL_DISPLAY_WIDTH * PBL_DISPLAY_HEIGHT)) {
      prv_screen_grid_draw_same_as(ctx, earlier);
      grid->shown[row][size] = prv_screen_grid_read(&ctx->dest_bitmap);
      return;
    }
  }
}

//! Rows to draw: a second row with nothing moving is left out
static unsigned int prv_screen_grid_num_rows_shown(const ScreenGrid *grid) {
  if (!grid->frames) {
    return grid->num_rows;
  }
  for (PreferredContentSize size = grid->first_size; size <= grid->last_size; size++) {
    if (!prv_screen_grid_is_still(grid, 1, size)) {
      return grid->num_rows;
    }
  }
  return 1;
}

//! True if every screen matches the first size's screen in its row
static bool prv_screen_grid_is_first_size_only(const ScreenGrid *grid) {
  for (unsigned int row = 0; row < prv_screen_grid_num_rows_shown(grid); row++) {
    for (PreferredContentSize size = grid->first_size + 1; size <= grid->last_size; size++) {
      // A blank screen matches the first size only if that is blank too
      if (!grid->shown[row][size] ||
          (prv_screen_grid_is_still(grid, row, size) !=
           prv_screen_grid_is_still(grid, row, grid->first_size))) {
        return false;
      }
    }
  }
  return true;
}

static GBitmap *prv_screen_grid_create_bitmap(const ScreenGrid *grid) {
  const unsigned int num_rows = prv_screen_grid_num_rows_shown(grid);
  const unsigned int num_columns =
      prv_screen_grid_is_first_size_only(grid) ? 1 : grid->last_size - grid->first_size + 1;
  // Padding separates columns and rows only when there are several
  const int16_t pad_x = (num_columns > 1) ? SCREEN_GRID_PADDING : 0;
  const int16_t pad_y = (num_rows > 1) ? SCREEN_GRID_PADDING : 0;
  const GSize bitmap_size = GSize(pad_x + num_columns * (PBL_DISPLAY_WIDTH + pad_x),
                                  pad_y + num_rows * (PBL_DISPLAY_HEIGHT + pad_y));
  GBitmap *bitmap = gbitmap_create_blank(
      bitmap_size, SCREEN_GRID_ONE_BIT ? GBitmapFormat1Bit : GBitmapFormat8Bit);
  memset(bitmap->addr, SCREEN_GRID_BACKGROUND, bitmap->row_size_bytes * bitmap_size.h);

  for (unsigned int row = 0; row < num_rows; row++) {
    for (unsigned int column = 0; column < num_columns; column++) {
      const PreferredContentSize size = grid->first_size + column;
      const uint8_t *pixels = grid->shown[row][size] ?: grid->rendered[row][size];
      pbl_test_assert(pixels);
      const int16_t x_offset = pad_x + column * (PBL_DISPLAY_WIDTH + pad_x);
      uint8_t *dest = (uint8_t *)bitmap->addr + (pad_y + row * (PBL_DISPLAY_HEIGHT + pad_y)) *
                                                   bitmap->row_size_bytes;
      for (int16_t y = 0; y < PBL_DISPLAY_HEIGHT; y++, dest += bitmap->row_size_bytes) {
        for (int16_t x = 0; x < PBL_DISPLAY_WIDTH; x++) {
          const uint8_t pixel = pixels[y * PBL_DISPLAY_WIDTH + x];
          const int16_t dest_x = x_offset + x;
          if (!SCREEN_GRID_ONE_BIT) {
            dest[dest_x] = pixel;
          } else if (pixel) {
            dest[dest_x / 8] |= 1 << (dest_x % 8);
          }
        }
      }
    }
  }
  return bitmap;
}

void screen_grid_check(ScreenGrid *grid, const char *pbi_file) {
  GBitmap *bitmap = prv_screen_grid_create_bitmap(grid);
  pbl_test_check(gbitmap_pbi_eq(bitmap, pbi_file));
  gbitmap_destroy(bitmap);
  for (unsigned int row = 0; row < SCREEN_GRID_MAX_ROWS; row++) {
    for (PreferredContentSize size = 0; size < NumPreferredContentSizes; size++) {
      free(grid->rendered[row][size]);
      free(grid->shown[row][size]);
    }
  }
}
