/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <pbl/drivers/display.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/sem.h>

#define BARS    8
#define SQUARE  16
#define SHOW_MS 3000

/* Colors are XRGB8888, and each channel all on or all off. */
static const uint32_t s_bar_colors[BARS] = {
  0xFFFFFFU, 0xFFFF00U, 0x00FFFFU, 0x00FF00U, 0xFF00FFU, 0xFF0000U, 0x0000FFU, 0x000000U,
};

static PBL_SEM_DEFINE(s_done, 0, 1);
static int s_status;

/* The index of a color in the palette of an I8 display: its red, green and blue bits. */
static uint8_t prv_index(uint32_t color) {
  return (uint8_t)(((color >> 21) & 4U) | ((color >> 14) & 2U) | ((color >> 7) & 1U));
}

static void prv_put_bits(uint8_t *row, uint16_t x, uint8_t bits, uint8_t value) {
  uint32_t shift = (x * bits) % 8U;
  uint8_t mask = (uint8_t)(((1U << bits) - 1U) << shift);

  row[x * bits / 8U] = (uint8_t)((row[x * bits / 8U] & ~mask) | ((value << shift) & mask));
}

static void prv_set_pixel(const struct pbl_display_props *props,
                          const struct pbl_display_buffer *fb, uint16_t x, uint16_t y,
                          uint32_t color) {
  uint8_t *row = &fb->data[y * fb->pitch];
  uint8_t *px;
  uint32_t r = (color >> 16) & 0xFFU;
  uint32_t g = (color >> 8) & 0xFFU;
  uint32_t b = color & 0xFFU;
  uint32_t luma = (r * 77U + g * 150U + b * 29U) >> 8;
  uint16_t rgb565 = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));

  switch (props->format) {
    case PBL_DISPLAY_FORMAT_MONO:
      prv_put_bits(row, x, 1U, luma != 0U ? 1U : 0U);
      break;
    case PBL_DISPLAY_FORMAT_L2:
      prv_put_bits(row, x, 2U, (uint8_t)(luma >> 6));
      break;
    case PBL_DISPLAY_FORMAT_L4:
      prv_put_bits(row, x, 4U, (uint8_t)(luma >> 4));
      break;
    case PBL_DISPLAY_FORMAT_L8:
      row[x] = (uint8_t)luma;
      break;
    case PBL_DISPLAY_FORMAT_XRGB1111:
      prv_put_bits(row, x, 4U, prv_index(color));
      break;
    case PBL_DISPLAY_FORMAT_XRGB2222:
      row[x] = (uint8_t)(((r >> 6) << 4) | ((g >> 6) << 2) | (b >> 6));
      break;
    case PBL_DISPLAY_FORMAT_I8:
      row[x] = prv_index(color);
      break;
    case PBL_DISPLAY_FORMAT_RGB565:
      px = &row[x * 2U];
      px[0] = (uint8_t)rgb565;
      px[1] = (uint8_t)(rgb565 >> 8);
      break;
    case PBL_DISPLAY_FORMAT_RGB565_BE:
      px = &row[x * 2U];
      px[0] = (uint8_t)(rgb565 >> 8);
      px[1] = (uint8_t)rgb565;
      break;
    case PBL_DISPLAY_FORMAT_RGB888:
      px = &row[x * 3U];
      px[0] = (uint8_t)b;
      px[1] = (uint8_t)g;
      px[2] = (uint8_t)r;
      break;
    case PBL_DISPLAY_FORMAT_XRGB8888:
      px = &row[x * 4U];
      px[0] = (uint8_t)b;
      px[1] = (uint8_t)g;
      px[2] = (uint8_t)r;
      px[3] = 0U;
      break;
  }
}

static void prv_draw_bars(const struct pbl_display_props *props,
                          const struct pbl_display_buffer *fb) {
  for (uint16_t y = 0U; y < props->height; y++) {
    for (uint16_t x = 0U; x < props->width; x++) {
      prv_set_pixel(props, fb, x, y, s_bar_colors[x * BARS / props->width]);
    }
  }
}

static void prv_draw_checkerboard(const struct pbl_display_props *props,
                                  const struct pbl_display_buffer *fb, uint16_t y0, uint16_t y1) {
  for (uint16_t y = y0; y <= y1; y++) {
    for (uint16_t x = 0U; x < props->width; x++) {
      prv_set_pixel(props, fb, x, y,
                    ((x / SQUARE + y / SQUARE) % 2U) != 0U ? 0xFFFFFFU : 0x000000U);
    }
  }
}

/* Runs from the display's interrupt: only hand the result over. */
static void prv_update_done(int status, void *arg) {
  s_status = status;
  pbl_sem_give(&s_done);
}

int main(void) {
  /* Size and pixel format: what a framebuffer for this display looks like. */
  const struct pbl_display_props *props = pbl_display_get_props(DISPLAY);
  uint16_t y0 = props->height * 2U / 3U;
  uint16_t y1 = props->height - 1U;
  uint16_t rows = pbl_display_max_update_rows(DISPLAY);
  struct pbl_display_buffer fb;
  int ret;

  printf("display: %dx%d, %s\n", props->width, props->height,
         pbl_display_format_name(props->format));

  /* The buffer is the whole frame: updates send rows of it, by their position on the display. */
  /* The frame the board reserves for the display, if any, or one from the heap. */
  bool reserved = pbl_display_get_framebuffer(DISPLAY, &fb) == 0;
  if (!reserved) {
    fb.pitch = pbl_display_format_pitch(props->format, props->width);
    fb.data = pbl_zalloc(fb.pitch * props->height);
    if (fb.data == nullptr) {
      fprintf(stderr, "display: no memory for a frame\n");
      return -ENOMEM;
    }
  }

  /* An I8 display shows each index as the color of its red, green and blue bits. */
  if (props->format == PBL_DISPLAY_FORMAT_I8) {
    uint32_t palette[8];

    for (uint8_t i = 0U; i < 8U; i++) {
      palette[i] = ((i & 4U) != 0U ? 0xFF0000U : 0U) | ((i & 2U) != 0U ? 0x00FF00U : 0U) |
                   ((i & 1U) != 0U ? 0x0000FFU : 0U);
    }

    ret = pbl_display_set_palette(DISPLAY, palette, 8U);
    if (ret != 0) {
      fprintf(stderr, "display: palette not set (%d)\n", ret);
      goto out;
    }
  }

  prv_draw_bars(props, &fb);
  ret = pbl_display_update_sync(DISPLAY, &fb, 0U, props->height - 1U);
  if (ret != 0) {
    fprintf(stderr, "display: update failed (%d)\n", ret);
    goto out;
  }

  printf("display: bars shown\n");
  pbl_sleep_ms(SHOW_MS);

  /*
   * Only the rows that changed, in the background: the callback says when they are out. An update
   * takes at most pbl_display_max_update_rows() rows, so a larger range goes in bands of that many,
   * one after the other.
   */
  prv_draw_checkerboard(props, &fb, y0, y1);
  for (uint32_t y = y0; y <= y1; y += rows) {
    uint16_t band_y1 = (uint16_t)PBL_MIN(y + rows - 1U, (uint32_t)y1);

    ret = pbl_display_update(DISPLAY, &fb, (uint16_t)y, band_y1, prv_update_done, nullptr);
    if (ret == 0) {
      (void)pbl_sem_take(&s_done, PBL_FOREVER);
      ret = s_status;
    }
    if (ret != 0) {
      fprintf(stderr, "display: update failed (%d)\n", ret);
      goto out;
    }
  }

  printf("display: checkerboard shown\n");
  pbl_sleep_ms(SHOW_MS);

  printf("Sample done\n");

out:
  if (!reserved) {
    pbl_free(fb.data);
  }

  return ret;
}
