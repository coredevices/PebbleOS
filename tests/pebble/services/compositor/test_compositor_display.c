/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/board.h>
#include <pbl/drivers/display/driver.h>
#include <pbl/kernel/timer.h>

#include <applib/graphics/framebuffer.h>
#include <applib/graphics/gcolor_definitions.h>
#include <clar.h>
#include <kernel/events.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/services/compositor/compositor_display.h>
#include <pebble/services/compositor/compositor_private.h>

// A display taking 24 rows per update, as a Sharp memory LCD with
// CONFIG_DISPLAY_MAX_UPDATE_ROWS=24, that completes from its interrupt. The flush starts the next
// band from the event KernelMain gets, which the test runs by hand.

#define ROWS        24
#define MAX_UPDATES 16
#define FILL        0x5aU

// The display cannot abort, so the class starts no timer
void pbl_timer_init(struct pbl_timer *timer, pbl_timer_fn_t fn) {
}

void pbl_timer_start(struct pbl_timer *timer, pbl_timeout_t delay) {
}

void pbl_timer_stop(struct pbl_timer *timer) {
}

static bool s_in_isr;

bool pbl_in_isr(void) {
  return s_in_isr;
}

// Events put from the interrupt, waiting for KernelMain
static PebbleEvent s_events[MAX_UPDATES];
static int s_num_events;

void event_put_isr(PebbleEvent *event) {
  cl_assert(s_num_events < MAX_UPDATES);
  s_events[s_num_events++] = *event;
}

// Framebuffer
///////////////////////////////////////////////////////////

static FrameBuffer s_fb;

FrameBuffer *compositor_get_framebuffer(void) {
  return &s_fb;
}

uint8_t *framebuffer_get_line(FrameBuffer *f, uint16_t y) {
  return &f->buffer[y * FRAMEBUFFER_BYTES_PER_ROW];
}

bool framebuffer_is_dirty(FrameBuffer *f) {
  return f->is_dirty;
}

void framebuffer_reset_dirty(FrameBuffer *f) {
  f->dirty_rect = GRectZero;
  f->is_dirty = false;
}

void compositor_app_framebuffer_mirror_invalidate(void) {
}

static void prv_mark_rows(int16_t y0, int16_t y1) {
  s_fb.dirty_rect = (GRect){{0, y0}, {PBL_DISPLAY_WIDTH, y1 - y0 + 1}};
  s_fb.is_dirty = true;
}

static uint8_t prv_pixel(uint16_t x, uint16_t y) {
  return framebuffer_get_line(&s_fb, y)[x];
}

// Board
///////////////////////////////////////////////////////////

const uint8_t BOARD_DISPLAY_CORNERS[] = {3, 1};
const uint8_t BOARD_DISPLAY_NUM_CORNERS = 2;

// Display
///////////////////////////////////////////////////////////

struct prv_update {
  uint16_t y0;
  uint16_t y1;
};

static struct prv_update s_updates[MAX_UPDATES];
static int s_num_updates;
// Update, counted from 1, that fails to start, or 0 for none
static int s_fail_start_at;

static int prv_init(const struct pbl_display *disp) {
  return 0;
}

static int prv_enable(const struct pbl_display *disp) {
  return 0;
}

static int prv_set_rotated(const struct pbl_display *disp, bool rotated) {
  return 0;
}

// Completes later, from prv_band_out()
static int prv_update(const struct pbl_display *disp, const struct pbl_display_buffer *buf,
                      uint16_t y0, uint16_t y1) {
  cl_assert(s_num_updates < MAX_UPDATES);
  s_updates[s_num_updates++] = (struct prv_update){.y0 = y0, .y1 = y1};

  return (s_num_updates == s_fail_start_at) ? -EIO : 0;
}

static const struct pbl_display_ops s_ops = {
  .init = prv_init,
  .enable = prv_enable,
  .disable = prv_enable,
  .set_rotated = prv_set_rotated,
  .update = prv_update,
};

PBL_DISPLAY_STATE_DEFINE(s_display);
static const struct pbl_display s_display =
    PBL_DISPLAY_INIT(s_display, "display", nullptr, &s_ops, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT,
                     PBL_DISPLAY_FORMAT_XRGB2222, false, .max_update_rows = ROWS);

const struct pbl_display *const DISPLAY = &s_display;

// The band in flight ends, from the display's interrupt
static void prv_band_out(int status) {
  s_in_isr = true;
  pbl_display_complete(&s_display, status);
  s_in_isr = false;
}

// KernelMain handles the events put meanwhile
static void prv_run_kernel_main(void) {
  for (int i = 0; i < s_num_events; i++) {
    cl_assert_equal_i(s_events[i].type, PEBBLE_CALLBACK_EVENT);
    s_events[i].callback.callback(s_events[i].callback.data);
  }
  s_num_events = 0;
}

static void prv_assert_update(int idx, uint16_t y0, uint16_t y1) {
  cl_assert_equal_i(s_updates[idx].y0, y0);
  cl_assert_equal_i(s_updates[idx].y1, y1);
}

// Flush handlers
///////////////////////////////////////////////////////////

static int s_handler_count;
static bool s_handler_success;

static void prv_handler(bool success) {
  s_handler_count++;
  s_handler_success = success;
}

static int s_refused_count;
static bool s_refused_success;

static void prv_refused_handler(bool success) {
  s_refused_count++;
  s_refused_success = success;
}

// Tests
///////////////////////////////////////////////////////////

void test_compositor_display__initialize(void) {
  static bool s_ready;

  s_num_updates = 0;
  s_fail_start_at = 0;
  s_num_events = 0;
  s_in_isr = false;
  s_handler_count = 0;
  s_handler_success = false;
  s_refused_count = 0;
  s_refused_success = true;

  memset(s_fb.buffer, FILL, sizeof(s_fb.buffer));
  framebuffer_reset_dirty(&s_fb);

  if (!s_ready) {
    cl_assert_equal_i(pbl_device_init(&s_display.dev), 0);
    compositor_display_init();
    s_ready = true;
  }
}

void test_compositor_display__cleanup(void) {
  // Every test leaves the flush over
  cl_assert(!compositor_display_update_in_progress());
  cl_assert(!pbl_display_update_in_progress(&s_display));
}

void test_compositor_display__flush_in_bands(void) {
  prv_mark_rows(10, 79);
  compositor_display_update(prv_handler);

  cl_assert_equal_i(s_num_updates, 1);
  prv_assert_update(0, 10, 33);
  cl_assert(compositor_display_update_in_progress());

  prv_band_out(0);
  // The next band starts on KernelMain, not from the interrupt
  cl_assert_equal_i(s_num_updates, 1);
  cl_assert(compositor_display_update_in_progress());
  prv_run_kernel_main();
  cl_assert_equal_i(s_num_updates, 2);
  prv_assert_update(1, 34, 57);

  prv_band_out(0);
  prv_run_kernel_main();
  cl_assert_equal_i(s_num_updates, 3);
  prv_assert_update(2, 58, 79);
  cl_assert_equal_i(s_handler_count, 0);

  prv_band_out(0);
  prv_run_kernel_main();
  cl_assert_equal_i(s_num_updates, 3);
  cl_assert_equal_i(s_handler_count, 1);
  cl_assert(s_handler_success);
  cl_assert(!framebuffer_is_dirty(&s_fb));
}

void test_compositor_display__flush_of_one_band(void) {
  prv_mark_rows(100, 100 + ROWS - 1);
  compositor_display_update(prv_handler);

  cl_assert_equal_i(s_num_updates, 1);
  prv_assert_update(0, 100, 100 + ROWS - 1);

  prv_band_out(0);
  prv_run_kernel_main();
  cl_assert_equal_i(s_num_updates, 1);
  cl_assert_equal_i(s_handler_count, 1);
  cl_assert(s_handler_success);
}

void test_compositor_display__band_failing_ends_the_flush_once(void) {
  prv_mark_rows(0, PBL_DISPLAY_HEIGHT - 1);
  compositor_display_update(prv_handler);

  // The corners are masked while the flush is out
  cl_assert_equal_i(prv_pixel(0, 0), GColorBlackARGB8);
  cl_assert_equal_i(prv_pixel(PBL_DISPLAY_WIDTH - 1, PBL_DISPLAY_HEIGHT - 1), GColorBlackARGB8);

  prv_band_out(0);
  prv_run_kernel_main();
  cl_assert_equal_i(s_num_updates, 2);

  prv_band_out(-EIO);
  prv_run_kernel_main();

  // No band after the failing one, one call of the handler, and the corners back
  cl_assert_equal_i(s_num_updates, 2);
  cl_assert_equal_i(s_handler_count, 1);
  cl_assert(!s_handler_success);
  cl_assert_equal_i(prv_pixel(0, 0), FILL);
  cl_assert_equal_i(prv_pixel(2, 0), FILL);
  cl_assert_equal_i(prv_pixel(PBL_DISPLAY_WIDTH - 1, PBL_DISPLAY_HEIGHT - 1), FILL);
  cl_assert_equal_i(prv_pixel(0, PBL_DISPLAY_HEIGHT - 2), FILL);
}

void test_compositor_display__band_failing_to_start_ends_the_flush_once(void) {
  s_fail_start_at = 2;
  prv_mark_rows(0, PBL_DISPLAY_HEIGHT - 1);
  compositor_display_update(prv_handler);

  prv_band_out(0);
  prv_run_kernel_main();

  cl_assert_equal_i(s_num_updates, 2);
  cl_assert_equal_i(s_handler_count, 1);
  cl_assert(!s_handler_success);
  cl_assert_equal_i(prv_pixel(0, 0), FILL);
  cl_assert_equal_i(prv_pixel(PBL_DISPLAY_WIDTH - 1, PBL_DISPLAY_HEIGHT - 1), FILL);
}

void test_compositor_display__flush_between_bands_is_refused(void) {
  prv_mark_rows(0, 47);
  compositor_display_update(prv_handler);

  // While a band is out
  compositor_display_update(prv_refused_handler);
  cl_assert_equal_i(s_refused_count, 1);
  cl_assert(!s_refused_success);

  // Between bands: the display is idle, but the flush is not over
  prv_band_out(0);
  cl_assert(!pbl_display_update_in_progress(&s_display));
  cl_assert(compositor_display_update_in_progress());
  compositor_display_update(prv_refused_handler);
  cl_assert_equal_i(s_refused_count, 2);
  cl_assert(!s_refused_success);
  cl_assert_equal_i(s_num_updates, 1);

  // The flush carries on as it was
  prv_run_kernel_main();
  cl_assert_equal_i(s_num_updates, 2);
  prv_assert_update(1, 24, 47);
  prv_band_out(0);
  prv_run_kernel_main();
  cl_assert_equal_i(s_num_updates, 2);
  cl_assert_equal_i(s_handler_count, 1);
  cl_assert(s_handler_success);
}
