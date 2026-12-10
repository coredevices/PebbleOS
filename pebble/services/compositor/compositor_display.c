/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/drivers/display.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/time.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <applib/graphics/framebuffer.h>
#include <applib/graphics/gcolor_definitions.h>
#include <applib/graphics/gtypes.h>
#include <kernel/events.h>
#include <kernel/pebble_tasks.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/services/compositor/compositor_private.h>

PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(display_update_count);
PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(display_flush_time_ms);

static void (*s_update_complete_handler)(bool success);

static uint64_t s_flush_start_ticks;
static uint32_t s_flush_count;
static uint64_t s_flush_ticks;

static uint16_t s_flush_y0;
static uint16_t s_flush_y1;
// From the start of a flush until its last band has started: the display is idle between bands,
// but the flush is not over
static bool s_flush_banding;
// First row of the next band to send, while banding
static uint16_t s_flush_next_y;
static struct pbl_display_buffer s_flush_buf;

// Corner pixels hidden by the glass, drawn into the framebuffer for the flush and undone after
// it. Holds the bytes of each masked row: [row][left, right][byte]
#ifdef COMPOSITOR_DISPLAY_CORNERS
static const uint8_t s_corners[] = {COMPOSITOR_DISPLAY_CORNERS};
static uint8_t *s_saved_corners;
static uint8_t s_corner_bytes;

#if PBL_BW
#define PIXEL_BYTE(x) ((x) / 8)
#else
#define PIXEL_BYTE(x) (x)
#endif

static void prv_mask_pixel(uint8_t *line, uint16_t x) {
#if PBL_BW
  line[x / 8] &= ~(1U << (x % 8));
#else
  line[x] = GColorBlackARGB8;
#endif
}

static uint8_t prv_corner_row(uint16_t y, uint8_t *save_idx) {
  const uint8_t rows = PBL_ARRAY_SIZE(s_corners);

  if (y < rows) {
    *save_idx = y;
    return s_corners[y];
  }

  if (y >= PBL_DISPLAY_HEIGHT - rows) {
    *save_idx = rows + (PBL_DISPLAY_HEIGHT - y - 1);
    return s_corners[PBL_DISPLAY_HEIGHT - y - 1];
  }

  return 0;
}

static void prv_corners_apply(FrameBuffer *fb, bool mask) {
  if (s_saved_corners == nullptr) {
    return;
  }

  for (uint16_t y = s_flush_y0; y <= s_flush_y1; y++) {
    uint8_t idx;
    const uint8_t width = prv_corner_row(y, &idx);
    if (width == 0) {
      continue;
    }

    uint8_t *line = (uint8_t *)framebuffer_get_line(fb, y);
    uint8_t *saved = &s_saved_corners[idx * 2 * s_corner_bytes];
    uint16_t left = PIXEL_BYTE(0);
    uint16_t right = PIXEL_BYTE(PBL_DISPLAY_WIDTH - width);
    uint16_t len = PIXEL_BYTE(width - 1) - left + 1;

    if (mask) {
      memcpy(saved, &line[left], len);
      memcpy(&saved[s_corner_bytes], &line[right], len);
      for (uint8_t x = 0; x < width; x++) {
        prv_mask_pixel(line, x);
        prv_mask_pixel(line, PBL_DISPLAY_WIDTH - x - 1);
      }
    } else {
      memcpy(&line[left], saved, len);
      memcpy(&line[right], &saved[s_corner_bytes], len);
    }
  }
}
#endif

static void prv_flush_finish(void *data) {
  bool success = (data == nullptr);

  s_flush_banding = false;

#ifdef COMPOSITOR_DISPLAY_CORNERS
  prv_corners_apply(compositor_get_framebuffer(), false);
#endif

  uint64_t elapsed = pbl_uptime_ticks() - s_flush_start_ticks;
  pbl_irq_lock();
  s_flush_count++;
  s_flush_ticks += elapsed;
  pbl_irq_unlock();

  framebuffer_reset_dirty(compositor_get_framebuffer());

  if (s_update_complete_handler) {
    s_update_complete_handler(success);
  }
}

static void prv_flush_done(int status, void *arg);

// Sends the next band of the flush, as many rows as the display takes per update
static void prv_flush_send(void) {
  uint16_t y0 = s_flush_next_y;
  uint16_t y1 = PBL_MIN(s_flush_y1, y0 + pbl_display_max_update_rows(DISPLAY) - 1U);

  s_flush_banding = (y1 < s_flush_y1);
  s_flush_next_y = y1 + 1U;

  if (pbl_display_update(DISPLAY, &s_flush_buf, y0, y1, prv_flush_done, nullptr) != 0) {
    prv_flush_finish((void *)1);
  }
}

// Runs on KernelMain once a band is out: sends the next one, or ends the flush
static void prv_band_done(void *data) {
  if (data == nullptr && s_flush_banding) {
    prv_flush_send();
    return;
  }

  prv_flush_finish(data);
}

// The display reports from its interrupt, a work queue, or synchronously from
// pbl_display_update(). Always continue on KernelMain.
static void prv_flush_done(int status, void *arg) {
  void *data = (status == 0) ? nullptr : (void *)1;

  if (!pbl_in_isr() && pebble_task_get_current() == PebbleTask_KernelMain) {
    prv_band_done(data);
    return;
  }

  PebbleEvent e = {
    .type = PEBBLE_CALLBACK_EVENT,
    .callback = {
      .callback = prv_band_done,
      .data = data,
    },
  };

  if (pbl_in_isr()) {
    event_put_isr(&e);
  } else {
    event_put(&e);
  }
}

void compositor_display_init(void) {
#if PBL_BW
  const enum pbl_display_format format = PBL_DISPLAY_FORMAT_MONO;
#else
  const enum pbl_display_format format = PBL_DISPLAY_FORMAT_XRGB2222;
#endif
  const struct pbl_display_props *props = pbl_display_get_props(DISPLAY);

  PBL_ASSERTN((props->width == PBL_DISPLAY_WIDTH) && (props->height == PBL_DISPLAY_HEIGHT) &&
              (props->format == format));
#if PBL_ROUND
  PBL_ASSERTN(props->round_mask != nullptr);
#endif

#ifdef COMPOSITOR_DISPLAY_CORNERS
  uint8_t max_width = 0;
  for (uint8_t i = 0; i < PBL_ARRAY_SIZE(s_corners); i++) {
    max_width = PBL_MAX(max_width, s_corners[i]);
  }

  if (max_width > 0) {
    s_corner_bytes = PIXEL_BYTE(max_width - 1) + 1;
    s_saved_corners = pbl_malloc_check(PBL_ARRAY_SIZE(s_corners) * 2 * 2 * s_corner_bytes);
  }
#endif
}

void compositor_display_update(void (*handle_update_complete_cb)(bool success)) {
  FrameBuffer *fb = compositor_get_framebuffer();
  if (!framebuffer_is_dirty(fb)) {
    return;
  }
  // Between bands the display is idle, but the flush is not over: refuse as the display would
  if (s_flush_banding) {
    if (handle_update_complete_cb) {
      handle_update_complete_cb(false);
    }
    return;
  }
  // Every flush drops the mirror; the compositor restores it after an app frame's flush
  compositor_app_framebuffer_mirror_invalidate();

  s_flush_y0 = fb->dirty_rect.origin.y;
  s_flush_y1 = fb->dirty_rect.origin.y + fb->dirty_rect.size.h - 1;
  s_update_complete_handler = handle_update_complete_cb;
  s_flush_start_ticks = pbl_uptime_ticks();

#ifdef COMPOSITOR_DISPLAY_CORNERS
  prv_corners_apply(fb, true);
#endif

  // The display takes the buffer until the update ends, and bands follow on from KernelMain
  s_flush_buf = (struct pbl_display_buffer){
    .data = (uint8_t *)framebuffer_get_line(fb, 0),
    .pitch = FRAMEBUFFER_BYTES_PER_ROW,
  };
  s_flush_next_y = s_flush_y0;

  prv_flush_send();
}

bool compositor_display_update_in_progress(void) {
  return pbl_display_update_in_progress(DISPLAY) || s_flush_banding;
}

static void prv_collect_display_stats(void) {
  pbl_irq_lock();
  uint32_t count = s_flush_count;
  uint64_t ticks = s_flush_ticks;
  s_flush_count = 0;
  s_flush_ticks = 0;
  pbl_irq_unlock();

  PBL_ANALYTICS_SET_UNSIGNED(display_update_count, count);
  PBL_ANALYTICS_SET_UNSIGNED(display_flush_time_ms, (uint32_t)((ticks * 1000) / PBL_TICK_HZ));
}
PBL_ANALYTICS_COLLECTOR_DEFINE(prv_collect_display_stats);
