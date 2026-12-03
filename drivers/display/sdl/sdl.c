/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "bottom.h"

#include <errno.h>
#include <string.h>

#include <pbl/drivers/display/sdl.h>

#ifdef CONFIG_DISPLAY_SDL_ROUND
#include <pbl/drivers/display/panel/ls013b7dd02.h>
#endif

static uint8_t s_fb[CONFIG_DISPLAY_SDL_WIDTH * CONFIG_DISPLAY_SDL_HEIGHT];
static bool s_enabled;

static void prv_flush(const struct pbl_display *disp) {
  if (s_enabled) {
    pbl_display_sdl__bottom_update(s_fb);
  }
}

static int prv_init(const struct pbl_display *disp) {
  const struct pbl_display_props *props = pbl_display_get_props(disp);

  if ((uint32_t)props->width * props->height > sizeof(s_fb)) {
    return -EINVAL;
  }

  // The window shows the display described here, round mask included
  pbl_display_sdl__bottom_set_geometry(props->width, props->height, props->round_mask);
  s_enabled = true;

  return 0;
}

static int prv_enable(const struct pbl_display *disp) {
  s_enabled = true;

  return 0;
}

static int prv_disable(const struct pbl_display *disp) {
  s_enabled = false;

  return 0;
}

static int prv_set_rotated(const struct pbl_display *disp, bool rotated) {
  return 0;
}

static int prv_update(const struct pbl_display *disp, const struct pbl_display_buffer *buf,
                      uint16_t y0, uint16_t y1) {
  for (uint16_t y = y0; y <= y1; y++) {
    const uint8_t *src = &buf->data[y * buf->pitch];
    uint8_t *dst = &s_fb[y * disp->props.width];

    if (disp->props.format == PBL_DISPLAY_FORMAT_MONO) {
      for (uint16_t x = 0U; x < disp->props.width; x++) {
        dst[x] = (src[x / 8U] & (1U << (x % 8U))) != 0U ? 0xffU : 0xc0U;
      }
    } else {
      memcpy(dst, src, disp->props.width);
    }
  }

  prv_flush(disp);
  pbl_display_complete(disp, 0);

  return 0;
}

static int prv_clear(const struct pbl_display *disp) {
  memset(s_fb, 0, sizeof(s_fb));
  prv_flush(disp);

  return 0;
}

const struct pbl_display_ops pbl_display_sdl_ops = {
  .init = prv_init,
  .enable = prv_enable,
  .disable = prv_disable,
  .set_rotated = prv_set_rotated,
  .update = prv_update,
  .clear = prv_clear,
};

#ifdef CONFIG_DISPLAY_SDL_MONO
#define FORMAT PBL_DISPLAY_FORMAT_MONO
#else
#define FORMAT PBL_DISPLAY_FORMAT_XRGB2222
#endif

#ifdef CONFIG_DISPLAY_SDL_ROUND
#define ROUND_MASK pbl_panel_ls013b7dd02_round_mask
#else
#define ROUND_MASK nullptr
#endif

PBL_DISPLAY_SDL_DEFINE(pbl_display_sdl, "display", CONFIG_DISPLAY_SDL_WIDTH,
                       CONFIG_DISPLAY_SDL_HEIGHT, FORMAT, .round_mask = ROUND_MASK);
