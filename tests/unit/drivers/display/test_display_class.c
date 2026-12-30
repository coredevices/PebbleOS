/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/display/driver.h>
#include <pbl/kernel/timer.h>

#include <pbl_test.h>

// The timer armed, if any: only one display has updates that time out
static struct pbl_timer *s_timer;

void pbl_timer_init(struct pbl_timer *timer, pbl_timer_fn_t fn) {
  timer->fn = fn;
}

void pbl_timer_start(struct pbl_timer *timer, pbl_timeout_t delay) {
  s_timer = timer;
}

void pbl_timer_stop(struct pbl_timer *timer) {
  if (s_timer == timer) {
    s_timer = nullptr;
  }
}

static void prv_time_out(void) {
  struct pbl_timer *timer = s_timer;

  s_timer = nullptr;
  if (timer != nullptr) {
    timer->fn(timer);
  }
}

#define WIDTH       16U
#define HEIGHT      100U
#define MAX_UPDATES 8

struct prv_update {
  uint16_t x0;
  uint16_t y0;
  uint16_t x1;
  uint16_t y1;
  const struct pbl_display_buffer *buf;
};

static struct prv_update s_updates[MAX_UPDATES];
static int s_num_updates;
// Update, counted from 1, that fails to start or ends with an error, or 0 for none
static int s_fail_start_at;
static int s_fail_status_at;
// Updates are left pending, for the test to complete
static bool s_hold;
// The time an update has runs out while it is being started
static bool s_slow_start;
static int s_aborts;

static uint8_t s_fb[(WIDTH / 8U) * HEIGHT];
static const struct pbl_display_buffer s_buf = {.data = s_fb, .pitch = WIDTH / 8U};

static int prv_init(const struct pbl_display *disp) {
  return 0;
}

static int prv_enable(const struct pbl_display *disp) {
  return 0;
}

static int prv_disable(const struct pbl_display *disp) {
  return 0;
}

static int prv_set_rotated(const struct pbl_display *disp, bool rotated) {
  return 0;
}

// Completes synchronously
static int prv_update(const struct pbl_display *disp, const struct pbl_display_buffer *buf,
                      uint16_t y0, uint16_t y1) {
  int n;

  pbl_test_assert(s_num_updates < MAX_UPDATES);
  s_updates[s_num_updates++] = (struct prv_update){.y0 = y0, .y1 = y1};
  n = s_num_updates;

  if (n == s_fail_start_at) {
    return -EIO;
  }

  if (s_slow_start) {
    prv_time_out();
  }

  if (s_hold) {
    return 0;
  }

  pbl_display_complete(disp, (n == s_fail_status_at) ? -ETIMEDOUT : 0);

  return 0;
}

static int prv_write(const struct pbl_display *disp, const struct pbl_display_buffer *buf,
                     uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
  pbl_test_assert(pbl_display_update_in_progress(disp));
  pbl_test_assert(s_num_updates < MAX_UPDATES);
  s_updates[s_num_updates++] =
      (struct prv_update){.x0 = x0, .y0 = y0, .x1 = x1, .y1 = y1, .buf = buf};

  return (s_num_updates == s_fail_start_at) ? -EIO : 0;
}

static void prv_abort(const struct pbl_display *disp) {
  s_aborts++;
}

static const struct pbl_display_ops s_ops = {
  .init = prv_init,
  .enable = prv_enable,
  .disable = prv_enable,
  .set_rotated = prv_set_rotated,
  .update = prv_update,
};

static const struct pbl_display_ops s_writing_ops = {
  .init = prv_init,
  .enable = prv_enable,
  .disable = prv_disable,
  .set_rotated = prv_set_rotated,
  .update = prv_update,
  .write = prv_write,
};

static const struct pbl_display_ops s_aborting_ops = {
  .init = prv_init,
  .enable = prv_enable,
  .disable = prv_disable,
  .set_rotated = prv_set_rotated,
  .update = prv_update,
  .abort = prv_abort,
};

PBL_DISPLAY_STATE_DEFINE(s_whole);
static const struct pbl_display s_whole = PBL_DISPLAY_INIT(s_whole, "whole", nullptr, &s_ops, WIDTH,
                                                           HEIGHT, PBL_DISPLAY_FORMAT_MONO, false);

PBL_DISPLAY_STATE_DEFINE(s_banded);
static const struct pbl_display s_banded =
    PBL_DISPLAY_INIT(s_banded, "banded", nullptr, &s_ops, WIDTH, HEIGHT, PBL_DISPLAY_FORMAT_MONO,
                     false, .max_update_rows = PBL_DISPLAY_MAX_UPDATE_ROWS(HEIGHT));

PBL_DISPLAY_STATE_DEFINE(s_writing);
static const struct pbl_display s_writing = PBL_DISPLAY_INIT(
    s_writing, "writing", nullptr, &s_writing_ops, WIDTH, HEIGHT, PBL_DISPLAY_FORMAT_MONO, false,
    .max_update_rows = PBL_DISPLAY_MAX_UPDATE_ROWS(HEIGHT));

PBL_DISPLAY_STATE_DEFINE(s_aborting);
static const struct pbl_display s_aborting =
    PBL_DISPLAY_INIT(s_aborting, "aborting", nullptr, &s_aborting_ops, WIDTH, HEIGHT,
                     PBL_DISPLAY_FORMAT_MONO, false);

static void prv_assert_update(int idx, uint16_t y0, uint16_t y1) {
  pbl_test_assert_eq(s_updates[idx].y0, y0);
  pbl_test_assert_eq(s_updates[idx].y1, y1);
}

static int s_cb_status;
static int s_cb_count;

static void prv_done(int status, void *arg) {
  s_cb_status = status;
  s_cb_count++;
}

PBL_TEST_SETUP(display_class) {
  s_num_updates = 0;
  s_fail_start_at = 0;
  s_fail_status_at = 0;
  s_hold = false;
  s_slow_start = false;
  s_aborts = 0;
  s_timer = nullptr;
  s_cb_status = 1;
  s_cb_count = 0;
  pbl_test_assert_eq(pbl_device_init(&s_whole.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_banded.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_writing.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_aborting.dev), 0);
}

PBL_TEST(display_class, max_rows_from_the_class_option) {
  pbl_test_assert_eq(PBL_DISPLAY_MAX_UPDATE_ROWS(HEIGHT), 24);
  pbl_test_assert_eq(PBL_DISPLAY_MAX_UPDATE_ROWS(10), 10);
  pbl_test_assert_eq(pbl_display_max_update_rows(&s_banded), 24);
  pbl_test_assert_eq(pbl_display_max_update_rows(&s_whole), HEIGHT);
}

PBL_TEST(display_class, update_takes_at_most_max_rows) {
  pbl_test_assert_eq(pbl_display_update(&s_banded, &s_buf, 10, 33, prv_done, nullptr), 0);
  pbl_test_assert_eq(s_cb_count, 1);
  pbl_test_assert_eq(s_cb_status, 0);

  pbl_test_assert_eq(pbl_display_update(&s_banded, &s_buf, 10, 34, prv_done, nullptr), -EINVAL);
  pbl_test_assert_eq(s_cb_count, 1);
  pbl_test_assert_eq(s_num_updates, 1);
  pbl_test_assert(!pbl_display_update_in_progress(&s_banded));
}

PBL_TEST(display_class, update_of_whole_panel) {
  pbl_test_assert_eq(pbl_display_update(&s_whole, &s_buf, 0, HEIGHT - 1, prv_done, nullptr), 0);
  pbl_test_assert_eq(s_num_updates, 1);
  prv_assert_update(0, 0, HEIGHT - 1);
}

PBL_TEST(display_class, sync_sends_whole_panel_at_once) {
  pbl_test_assert_eq(pbl_display_update_sync(&s_whole, &s_buf, 0, HEIGHT - 1), 0);
  pbl_test_assert_eq(s_num_updates, 1);
  prv_assert_update(0, 0, HEIGHT - 1);
}

PBL_TEST(display_class, sync_sends_in_bands) {
  pbl_test_assert_eq(pbl_display_update_sync(&s_banded, &s_buf, 0, HEIGHT - 1), 0);
  pbl_test_assert_eq(s_num_updates, 5);
  prv_assert_update(0, 0, 23);
  prv_assert_update(1, 24, 47);
  prv_assert_update(2, 48, 71);
  prv_assert_update(3, 72, 95);
  prv_assert_update(4, 96, 99);
}

PBL_TEST(display_class, sync_bands_a_range) {
  pbl_test_assert_eq(pbl_display_update_sync(&s_banded, &s_buf, 30, 60), 0);
  pbl_test_assert_eq(s_num_updates, 2);
  prv_assert_update(0, 30, 53);
  prv_assert_update(1, 54, 60);

  s_num_updates = 0;
  pbl_test_assert_eq(pbl_display_update_sync(&s_banded, &s_buf, 99, 99), 0);
  pbl_test_assert_eq(s_num_updates, 1);
  prv_assert_update(0, 99, 99);
}

PBL_TEST(display_class, sync_stops_at_a_band_failing_to_start) {
  s_fail_start_at = 2;
  pbl_test_assert_eq(pbl_display_update_sync(&s_banded, &s_buf, 0, HEIGHT - 1), -EIO);
  pbl_test_assert_eq(s_num_updates, 2);
  pbl_test_assert(!pbl_display_update_in_progress(&s_banded));
}

PBL_TEST(display_class, sync_stops_at_a_band_failing) {
  s_fail_status_at = 3;
  pbl_test_assert_eq(pbl_display_update_sync(&s_banded, &s_buf, 0, HEIGHT - 1), -ETIMEDOUT);
  pbl_test_assert_eq(s_num_updates, 3);
  pbl_test_assert(!pbl_display_update_in_progress(&s_banded));
}

PBL_TEST(display_class, sync_rejects_invalid_range) {
  pbl_test_assert_eq(pbl_display_update_sync(&s_banded, &s_buf, 0, HEIGHT), -EINVAL);
  pbl_test_assert_eq(pbl_display_update_sync(&s_banded, &s_buf, 50, 49), -EINVAL);
  pbl_test_assert_eq(s_num_updates, 0);
}

PBL_TEST(display_class, write_sends_an_area) {
  pbl_test_assert_eq(pbl_display_write(&s_writing, &s_buf, 8, 10, 15, 90), 0);
  pbl_test_assert_eq(s_num_updates, 1);
  pbl_test_assert_eq(s_updates[0].x0, 8);
  pbl_test_assert_eq(s_updates[0].x1, 15);
  prv_assert_update(0, 10, 90);
  pbl_test_assert(s_updates[0].buf == &s_buf);
  pbl_test_assert(!pbl_display_update_in_progress(&s_writing));
}

PBL_TEST(display_class, write_sends_an_area_ending_inside_the_rows) {
  pbl_test_assert_eq(pbl_display_write(&s_writing, &s_buf, 0, 10, 7, 10), 0);
  pbl_test_assert_eq(s_num_updates, 1);
  pbl_test_assert_eq(s_updates[0].x0, 0);
  pbl_test_assert_eq(s_updates[0].x1, 7);
  prv_assert_update(0, 10, 10);
}

PBL_TEST(display_class, write_waits_for_no_update) {
  s_hold = true;
  pbl_test_assert_eq(pbl_display_update(&s_writing, &s_buf, 0, 7, prv_done, nullptr), 0);
  pbl_test_assert_eq(pbl_display_write(&s_writing, &s_buf, 0, 0, WIDTH - 1, 7), -EBUSY);
  pbl_test_assert_eq(s_num_updates, 1);
  pbl_test_assert(pbl_display_update_in_progress(&s_writing));

  pbl_display_complete(&s_writing, 0);
  pbl_test_assert_eq(s_cb_count, 1);
  pbl_test_assert_eq(pbl_display_write(&s_writing, &s_buf, 0, 0, WIDTH - 1, 7), 0);
  pbl_test_assert_eq(s_num_updates, 2);
}

PBL_TEST(display_class, write_takes_a_pitch_of_at_least_the_area) {
  const struct pbl_display_buffer narrow = {.data = s_fb, .pitch = 1U};

  pbl_test_assert_eq(pbl_display_write(&s_writing, &narrow, 0, 0, WIDTH - 1, 7), -EINVAL);
  pbl_test_assert_eq(s_num_updates, 0);

  pbl_test_assert_eq(pbl_display_write(&s_writing, &narrow, 8, 0, WIDTH - 1, 7), 0);
  pbl_test_assert_eq(s_num_updates, 1);
  pbl_test_assert(s_updates[0].buf == &narrow);
}

PBL_TEST(display_class, takes_areas_with_a_driver_that_writes) {
  pbl_test_assert(pbl_display_takes_areas(&s_writing));
  pbl_test_assert(!pbl_display_takes_areas(&s_whole));
  pbl_test_assert(!pbl_display_takes_areas(&s_banded));
}

PBL_TEST(display_class, write_reports_a_failure) {
  s_fail_start_at = 1;
  pbl_test_assert_eq(pbl_display_write(&s_writing, &s_buf, 0, 0, WIDTH - 1, 7), -EIO);
  pbl_test_assert(!pbl_display_update_in_progress(&s_writing));
}

PBL_TEST(display_class, write_rejects_invalid_area) {
  pbl_test_assert_eq(pbl_display_write(&s_writing, &s_buf, 0, 0, WIDTH - 1, HEIGHT), -EINVAL);
  pbl_test_assert_eq(pbl_display_write(&s_writing, &s_buf, 0, 50, WIDTH - 1, 49), -EINVAL);
  pbl_test_assert_eq(pbl_display_write(&s_writing, &s_buf, 0, 0, WIDTH, 7), -EINVAL);
  pbl_test_assert_eq(pbl_display_write(&s_writing, &s_buf, 8, 0, 7, 7), -EINVAL);
  pbl_test_assert_eq(s_num_updates, 0);
}

PBL_TEST(display_class, write_takes_whole_bytes_of_the_rows) {
  pbl_test_assert_eq(pbl_display_write(&s_writing, &s_buf, 4, 0, WIDTH - 1, 7), -EINVAL);
  pbl_test_assert_eq(pbl_display_write(&s_writing, &s_buf, 0, 0, 11, 7), -EINVAL);
  pbl_test_assert_eq(s_num_updates, 0);
}

PBL_TEST(display_class, write_needs_a_display_that_takes_areas) {
  pbl_test_assert_eq(pbl_display_write(&s_whole, &s_buf, 0, 0, WIDTH - 1, 7), -ENOTSUP);
  pbl_test_assert_eq(s_num_updates, 0);
}

PBL_TEST(display_class, update_times_out) {
  s_hold = true;
  pbl_test_assert_eq(pbl_display_update(&s_aborting, &s_buf, 0, 7, prv_done, nullptr), 0);
  pbl_test_assert(s_timer != nullptr);

  prv_time_out();
  pbl_test_assert_eq(s_aborts, 1);
  pbl_test_assert_eq(s_cb_count, 1);
  pbl_test_assert_eq(s_cb_status, -ETIMEDOUT);
  pbl_test_assert(!pbl_display_update_in_progress(&s_aborting));

  // A completion that comes late is dropped
  pbl_display_complete(&s_aborting, 0);
  pbl_test_assert_eq(s_cb_count, 1);
}

PBL_TEST(display_class, update_does_not_time_out_while_it_starts) {
  s_hold = true;
  s_slow_start = true;
  pbl_test_assert_eq(pbl_display_update(&s_aborting, &s_buf, 0, 7, prv_done, nullptr), 0);
  pbl_test_assert_eq(s_aborts, 0);
  pbl_test_assert_eq(s_cb_count, 0);
  pbl_test_assert(pbl_display_update_in_progress(&s_aborting));
  pbl_test_assert(s_timer != nullptr);

  pbl_display_complete(&s_aborting, 0);
  pbl_test_assert_eq(s_cb_count, 1);
  pbl_test_assert_eq(s_cb_status, 0);
  pbl_test_assert(s_timer == nullptr);
}

PBL_TEST(display_class, update_that_ended_has_no_timeout) {
  pbl_test_assert_eq(pbl_display_update(&s_aborting, &s_buf, 0, 7, prv_done, nullptr), 0);
  pbl_test_assert_eq(s_cb_count, 1);
  pbl_test_assert(s_timer == nullptr);

  s_fail_start_at = 2;
  pbl_test_assert_eq(pbl_display_update(&s_aborting, &s_buf, 0, 7, prv_done, nullptr), -EIO);
  pbl_test_assert(!pbl_display_update_in_progress(&s_aborting));
  pbl_test_assert(s_timer == nullptr);
}
