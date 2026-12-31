/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/drivers/audio.h>
#include <pbl/kernel/scratch.h>
#include <pbl/kernel/work.h>

#include <pbl_test.h>
#include <services/mic_manager/mic_source.h>

#define PERIOD_FRAMES  320
#define FIFO_MAX_BYTES (320 * 16 * sizeof(int16_t))
#define FIFO_MIN_BYTES (128 * 16 * sizeof(int16_t))

// Fake microphone
////////////////////////////////////////////////////////////////

// Only its address matters.
static const int s_mic;
const struct pbl_audio *const MIC = (const struct pbl_audio *)&s_mic;

static struct pbl_audio_stream s_stream;
static bool s_running;
static int s_start_ret;
static int s_start_count;
static int s_stop_count;
static int s_periods_given_back;

int pbl_audio_start(const struct pbl_audio *audio, enum pbl_audio_dir dir,
                    const struct pbl_audio_stream *stream) {
  pbl_test_assert_ptr_eq(audio, MIC);
  pbl_test_assert_eq(dir, PBL_AUDIO_CAPTURE);
  pbl_test_assert(!s_running);
  s_start_count++;
  if (s_start_ret != 0) {
    return s_start_ret;
  }
  s_stream = *stream;
  s_running = true;
  return 0;
}

int pbl_audio_stop(const struct pbl_audio *audio, enum pbl_audio_dir dir) {
  pbl_test_assert_ptr_eq(audio, MIC);
  pbl_test_assert_eq(dir, PBL_AUDIO_CAPTURE);
  s_running = false;
  s_stop_count++;
  return 0;
}

int pbl_audio_period_ready(const struct pbl_audio *audio, enum pbl_audio_dir dir, void *period) {
  s_periods_given_back++;
  return 0;
}

size_t pbl_audio_ring_bytes(const struct pbl_audio_stream *stream) {
  return stream->period_frames * stream->channels * sizeof(int16_t) * stream->periods;
}

static bool s_buf_alloc_fails;
static int s_buf_live;

void *pbl_audio_buf_alloc(size_t size) {
  if (s_buf_alloc_fails) {
    return nullptr;
  }
  s_buf_live++;
  return calloc(1, size);
}

void pbl_audio_buf_free(void *buf) {
  if (buf != nullptr) {
    s_buf_live--;
  }
  free(buf);
}

// Fake scratch heap
////////////////////////////////////////////////////////////////

static size_t s_max_free;
// Allocations larger than this fail even though max_free allows them.
static size_t s_malloc_limit;
static size_t s_last_malloc_size;
static int s_scratch_live;

void pbl_scratch_get_stats(struct pbl_scratch_stats *stats) {
  *stats = (struct pbl_scratch_stats){.max_free = s_max_free};
}

void *pbl_scratch_malloc(size_t size) {
  s_last_malloc_size = size;
  if (size > s_malloc_limit) {
    return nullptr;
  }
  s_scratch_live++;
  return malloc(size);
}

void pbl_scratch_free(void *ptr) {
  if (ptr != nullptr) {
    s_scratch_live--;
  }
  free(ptr);
}

// Fake system work queue
////////////////////////////////////////////////////////////////

#define MAX_WORK 4

static pbl_work_call_fn_t s_work[MAX_WORK];
static int s_work_count;
static bool s_work_full;

bool pbl_sys_work_try_call(pbl_work_call_fn_t cb, void *data) {
  if (s_work_full) {
    return false;
  }
  pbl_test_assert_lt(s_work_count, MAX_WORK);
  s_work[s_work_count++] = cb;
  return true;
}

// Runs the queued callbacks, one round: what they queue stays queued.
static int prv_run_work(void) {
  pbl_work_call_fn_t work[MAX_WORK];
  const int count = s_work_count;

  memcpy(work, s_work, sizeof(work));
  s_work_count = 0;
  for (int i = 0; i < count; i++) {
    work[i](nullptr);
  }

  return count;
}

static int s_wdt_feeds;

void pbl_task_wdt_feed_self(void) {
  s_wdt_feeds++;
}

// Client
////////////////////////////////////////////////////////////////

#define FRAME_LEN   160
#define MAX_SAMPLES (64 * FRAME_LEN)

static int16_t s_frame[3 * FRAME_LEN];
static size_t s_frame_len;
static int16_t s_received[MAX_SAMPLES];
static size_t s_received_count;
static int s_handler_calls;
static void *s_handler_context;

static void prv_handler(int16_t *samples, size_t sample_count, void *context) {
  pbl_test_assert_ptr_eq(samples, s_frame);
  pbl_test_assert_eq(sample_count, s_frame_len);
  pbl_test_assert_le(s_received_count + sample_count, MAX_SAMPLES);
  memcpy(&s_received[s_received_count], samples, sample_count * sizeof(int16_t));
  s_received_count += sample_count;
  s_handler_calls++;
  s_handler_context = context;
}

// The device fills a period with consecutive sample values, from where the last one ended.
static int16_t s_next_sample;

static void prv_capture_period(void) {
  int16_t *period = s_stream.buf;

  pbl_test_assert(s_running);
  for (int i = 0; i < PERIOD_FRAMES; i++) {
    period[i] = s_next_sample++;
  }
  s_stream.period_done(MIC, PBL_AUDIO_CAPTURE, period, &(struct pbl_audio_pos){}, s_stream.arg);
}

static void prv_assert_received_from(int16_t first) {
  for (size_t i = 0; i < s_received_count; i++) {
    pbl_test_assert_eq(s_received[i], (int16_t)(first + i));
  }
}

static int s_context;

PBL_TEST_SETUP(mic_source) {
  s_stream = (struct pbl_audio_stream){};
  s_running = false;
  s_start_ret = 0;
  s_start_count = 0;
  s_stop_count = 0;
  s_periods_given_back = 0;
  s_buf_alloc_fails = false;
  s_buf_live = 0;
  s_max_free = 64 * 1024;
  s_malloc_limit = SIZE_MAX;
  s_last_malloc_size = 0;
  s_scratch_live = 0;
  s_work_count = 0;
  s_work_full = false;
  s_wdt_feeds = 0;
  s_received_count = 0;
  s_handler_calls = 0;
  s_handler_context = nullptr;
  s_next_sample = 0;
  s_frame_len = FRAME_LEN;
}

PBL_TEST_TEARDOWN(mic_source) {
  mic_source_stop();
  s_work_count = 0;
  pbl_test_assert_eq(s_buf_live, 0);
  pbl_test_assert_eq(s_scratch_live, 0);
}

// Named to run first, while the source has never started.
PBL_TEST(mic_source, before_any_start_stop_does_nothing) {
  mic_source_stop();
  pbl_test_assert_eq(s_stop_count, 0);
}

PBL_TEST(mic_source, start_streams_the_mic) {
  pbl_test_assert(mic_source_start(prv_handler, &s_context, s_frame, FRAME_LEN));

  pbl_test_assert_eq(s_start_count, 1);
  pbl_test_assert_eq(s_stream.rate, 16000);
  pbl_test_assert_eq(s_stream.channels, 1);
  pbl_test_assert_eq(s_stream.period_frames, PERIOD_FRAMES);
  pbl_test_assert_eq(s_stream.periods, 2);
  pbl_test_assert(s_stream.buf != nullptr);
  pbl_test_assert(s_stream.period_done != nullptr);
  pbl_test_assert_eq(s_buf_live, 1);
  // The longest queue, as memory allows it.
  pbl_test_assert_eq(s_last_malloc_size, FIFO_MAX_BYTES);
}

PBL_TEST(mic_source, second_start_is_refused) {
  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));
  pbl_test_assert(!mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));
  pbl_test_assert_eq(s_start_count, 1);
}

PBL_TEST(mic_source, periods_reach_the_handler_in_frames) {
  pbl_test_assert(mic_source_start(prv_handler, &s_context, s_frame, FRAME_LEN));

  prv_capture_period();
  // The device gets its period back right away.
  pbl_test_assert_eq(s_periods_given_back, 1);
  // Nothing from the interrupt itself.
  pbl_test_assert_eq(s_handler_calls, 0);
  pbl_test_assert_eq(s_work_count, 1);

  pbl_test_assert_eq(prv_run_work(), 1);
  pbl_test_assert_eq(s_handler_calls, PERIOD_FRAMES / FRAME_LEN);
  pbl_test_assert_ptr_eq(s_handler_context, &s_context);
  pbl_test_assert_eq(s_received_count, PERIOD_FRAMES);
  prv_assert_received_from(0);
  pbl_test_assert_eq(s_wdt_feeds, s_handler_calls);
  // All taken: nothing more to do.
  pbl_test_assert_eq(s_work_count, 0);

  prv_capture_period();
  prv_run_work();
  pbl_test_assert_eq(s_received_count, 2 * PERIOD_FRAMES);
  prv_assert_received_from(0);
}

PBL_TEST(mic_source, frames_longer_than_a_period_wait_for_enough) {
  s_frame_len = 3 * FRAME_LEN;
  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, s_frame_len));

  prv_capture_period();
  pbl_test_assert_eq(s_work_count, 0);

  prv_capture_period();
  pbl_test_assert_eq(s_work_count, 1);
  prv_run_work();
  pbl_test_assert_eq(s_handler_calls, 1);
  pbl_test_assert_eq(s_received_count, 3 * FRAME_LEN);
  prv_assert_received_from(0);
  // The rest waits for a whole frame.
  pbl_test_assert_eq(s_work_count, 0);
}

PBL_TEST(mic_source, one_dispatch_at_a_time) {
  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));

  prv_capture_period();
  prv_capture_period();
  // The second period finds the dispatch pending.
  pbl_test_assert_eq(s_work_count, 1);

  prv_run_work();
  pbl_test_assert_eq(s_received_count, 2 * PERIOD_FRAMES);
  prv_assert_received_from(0);
}

PBL_TEST(mic_source, long_backlogs_are_taken_in_batches) {
  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));

  // 20 frames waiting.
  for (int i = 0; i < 10; i++) {
    prv_capture_period();
  }
  pbl_test_assert_eq(s_work_count, 1);

  // At most 8 frames a callback, leaving time to the others; then it comes back for the rest.
  prv_run_work();
  pbl_test_assert_eq(s_handler_calls, 8);
  pbl_test_assert_eq(s_work_count, 1);
  prv_run_work();
  pbl_test_assert_eq(s_handler_calls, 16);
  prv_run_work();
  pbl_test_assert_eq(s_handler_calls, 20);
  pbl_test_assert_eq(s_work_count, 0);
  prv_assert_received_from(0);
}

PBL_TEST(mic_source, full_queue_drops_the_oldest_samples) {
  const int fifo_periods = FIFO_MAX_BYTES / (PERIOD_FRAMES * sizeof(int16_t));

  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));

  // One period more than the queue holds.
  for (int i = 0; i < fifo_periods + 1; i++) {
    prv_capture_period();
  }
  while (prv_run_work() > 0) {
  }

  pbl_test_assert_eq(s_received_count, fifo_periods * PERIOD_FRAMES);
  prv_assert_received_from(PERIOD_FRAMES);
}

PBL_TEST(mic_source, busy_work_queue_is_retried_on_the_next_period) {
  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));

  s_work_full = true;
  prv_capture_period();
  pbl_test_assert_eq(s_work_count, 0);

  s_work_full = false;
  prv_capture_period();
  pbl_test_assert_eq(s_work_count, 1);
  prv_run_work();
  pbl_test_assert_eq(s_received_count, 2 * PERIOD_FRAMES);
  prv_assert_received_from(0);
}

PBL_TEST(mic_source, busy_work_queue_leaves_a_backlog_for_the_next_period) {
  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));

  for (int i = 0; i < 5; i++) {
    prv_capture_period();
  }

  // The batch cannot queue its follow-up.
  s_work_full = true;
  prv_run_work();
  pbl_test_assert_eq(s_handler_calls, 8);
  pbl_test_assert_eq(s_work_count, 0);

  // The next period schedules again and the rest arrives.
  s_work_full = false;
  prv_capture_period();
  pbl_test_assert_eq(s_work_count, 1);
  while (prv_run_work() > 0) {
  }
  pbl_test_assert_eq(s_received_count, 6 * PERIOD_FRAMES);
  prv_assert_received_from(0);
}

PBL_TEST(mic_source, stop_ends_the_stream) {
  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));

  mic_source_stop();
  pbl_test_assert_eq(s_stop_count, 1);
  pbl_test_assert(!s_running);
  pbl_test_assert_eq(s_buf_live, 0);
  pbl_test_assert_eq(s_scratch_live, 0);

  // A second stop does nothing.
  mic_source_stop();
  pbl_test_assert_eq(s_stop_count, 1);

  // And it starts again.
  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));
}

PBL_TEST(mic_source, dispatch_after_stop_delivers_nothing) {
  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));

  prv_capture_period();
  mic_source_stop();
  prv_run_work();

  pbl_test_assert_eq(s_handler_calls, 0);
  pbl_test_assert_eq(s_work_count, 0);
}

PBL_TEST(mic_source, drain_delivers_what_is_queued) {
  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));

  // 20 frames waiting, taken in batches of 8
  for (int i = 0; i < 10; i++) {
    prv_capture_period();
  }
  pbl_test_assert(mic_source_drain());
  pbl_test_assert(!s_running);
  pbl_test_assert_eq(s_handler_calls, 8);
  pbl_test_assert(mic_source_drain());
  pbl_test_assert(!mic_source_drain());
  pbl_test_assert_eq(s_handler_calls, 20);
  pbl_test_assert_eq(s_received_count, 10 * PERIOD_FRAMES);
  prv_assert_received_from(0);

  // Nothing is left, neither for another drain nor for the dispatch still queued
  pbl_test_assert(!mic_source_drain());
  prv_run_work();
  pbl_test_assert_eq(s_handler_calls, 20);

  // The device is only stopped once
  mic_source_stop();
  pbl_test_assert_eq(s_stop_count, 1);
  pbl_test_assert(!mic_source_drain());

  // The next recording is a normal one
  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));
  mic_source_stop();
  pbl_test_assert_eq(s_stop_count, 2);
}

PBL_TEST(mic_source, drain_pads_the_last_frame_with_silence) {
  s_frame_len = 3 * FRAME_LEN;
  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, s_frame_len));

  s_next_sample = 1;
  prv_capture_period();
  pbl_test_assert(!mic_source_drain());
  pbl_test_assert_eq(s_handler_calls, 1);
  for (int i = 0; i < 3 * FRAME_LEN; i++) {
    pbl_test_assert_eq(s_received[i], (i < PERIOD_FRAMES) ? (i + 1) : 0);
  }
}

PBL_TEST(mic_source, queue_shrinks_to_what_the_heap_has) {
  // Room for 200 ms of queue: 192 ms is the longest step that fits.
  s_max_free = 200 * 16 * sizeof(int16_t);

  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));
  pbl_test_assert_eq(s_last_malloc_size, 192 * 16 * sizeof(int16_t));
}

PBL_TEST(mic_source, queue_shrinks_when_a_large_allocation_fails) {
  // Fragmented: the largest block is reported free, but smaller ones only are handed out.
  s_malloc_limit = 256 * 16 * sizeof(int16_t);

  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));
  pbl_test_assert_eq(s_last_malloc_size, 256 * 16 * sizeof(int16_t));
}

PBL_TEST(mic_source, no_start_without_room_for_the_shortest_queue) {
  s_max_free = FIFO_MIN_BYTES - 1;

  pbl_test_assert(!mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));
  pbl_test_assert_eq(s_start_count, 0);
  pbl_test_assert_eq(s_buf_live, 0);

  // The shortest queue is enough.
  s_max_free = FIFO_MIN_BYTES;
  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));
  pbl_test_assert_eq(s_last_malloc_size, FIFO_MIN_BYTES);
}

PBL_TEST(mic_source, no_start_without_a_ring) {
  s_buf_alloc_fails = true;

  pbl_test_assert(!mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));
  pbl_test_assert_eq(s_start_count, 0);
  pbl_test_assert_eq(s_last_malloc_size, 0);
}

PBL_TEST(mic_source, mic_that_fails_to_start) {
  s_start_ret = -EIO;

  pbl_test_assert(!mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));
  pbl_test_assert_eq(s_start_count, 1);
  pbl_test_assert_eq(s_buf_live, 0);
  pbl_test_assert_eq(s_scratch_live, 0);

  // Not left running: a later start works, and a stop does not stop the device.
  mic_source_stop();
  pbl_test_assert_eq(s_stop_count, 0);
  s_start_ret = 0;
  pbl_test_assert(mic_source_start(prv_handler, nullptr, s_frame, FRAME_LEN));
}
