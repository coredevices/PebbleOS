/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "speech_end.h"

#include <fff.h>
#include <fvad.h>
#include <pbl_test.h>
#include <pebble/services/mic_manager.h>

FAKE_VALUE_FUNC(Fvad *, fvad_new);
FAKE_VOID_FUNC(fvad_free, Fvad *);
FAKE_VALUE_FUNC(int, fvad_set_mode, Fvad *, int);
FAKE_VALUE_FUNC(int, fvad_set_sample_rate, Fvad *, int);
FAKE_VALUE_FUNC(int, fvad_process, Fvad *, const int16_t *, size_t);

#define FAKES(FAKE)          \
  FAKE(fvad_new)             \
  FAKE(fvad_free)            \
  FAKE(fvad_set_mode)        \
  FAKE(fvad_set_sample_rate) \
  FAKE(fvad_process)

// 20 ms frames
#define FRAMES(ms) ((ms) / 20)

static SpeechEnd s_end;
static int16_t s_frame[320];
//! Frame of the last prv_feed() enough speech was heard at, 0 if none
static int s_speech_at;

//! Feeds frames the detector takes as speech or not
//! @return how many frames in the speech ended, 0 if it did not
static int prv_feed(bool speech, int frames) {
  fvad_process_fake.return_val = speech ? 1 : 0;
  s_speech_at = 0;
  for (int i = 1; i <= frames; i++) {
    switch (speech_end_process(&s_end, s_frame, 320)) {
      case SpeechEndResultSpeech:
        s_speech_at = i;
        break;
      case SpeechEndResultEnd:
        return i;
      case SpeechEndResultNone:
        break;
    }
  }
  return 0;
}

PBL_TEST_SETUP(speech_end) {
  FAKES(RESET_FAKE);
  fvad_new_fake.return_val = (Fvad *)s_frame;
  pbl_test_assert(speech_end_init(&s_end));
  pbl_test_assert_eq(fvad_set_sample_rate_fake.arg1_val, MIC_MANAGER_SAMPLE_RATE);
}

PBL_TEST_TEARDOWN(speech_end) {
  speech_end_deinit(&s_end);
}

PBL_TEST(speech_end, ends_two_seconds_after_speech) {
  pbl_test_assert_eq(prv_feed(false, FRAMES(1000)), 0);
  pbl_test_assert_eq(prv_feed(true, FRAMES(1000)), 0);
  pbl_test_assert_eq(s_speech_at, FRAMES(300));
  pbl_test_assert_eq(prv_feed(false, FRAMES(5000)), FRAMES(2000));

  // Reported once
  pbl_test_assert_eq(prv_feed(false, FRAMES(5000)), 0);
}

PBL_TEST(speech_end, never_ends_without_speech) {
  pbl_test_assert_eq(prv_feed(false, FRAMES(5000)), 0);

  // Too short to be speech
  pbl_test_assert_eq(prv_feed(true, FRAMES(200)), 0);
  pbl_test_assert_eq(prv_feed(false, FRAMES(5000)), 0);
}

PBL_TEST(speech_end, speech_with_gaps_arms) {
  pbl_test_assert_eq(prv_feed(true, FRAMES(200)), 0);
  pbl_test_assert_eq(prv_feed(false, FRAMES(100)), 0);
  pbl_test_assert_eq(prv_feed(true, FRAMES(200)), 0);
  pbl_test_assert_eq(prv_feed(false, FRAMES(5000)), FRAMES(2000));
}

PBL_TEST(speech_end, arms_at_300_ms_of_speech) {
  // Two qualifying bursts totaling 280 ms
  pbl_test_assert_eq(prv_feed(true, 7), 0);
  pbl_test_assert_eq(prv_feed(false, FRAMES(100)), 0);
  pbl_test_assert_eq(prv_feed(true, 7), 0);
  pbl_test_assert_eq(s_speech_at, 0);
  pbl_test_assert_eq(prv_feed(false, FRAMES(5000)), 0);

  // A five-frame burst does not count. Six and nine frames total 300 ms.
  pbl_test_assert_eq(prv_feed(true, 5), 0);
  pbl_test_assert_eq(prv_feed(false, FRAMES(100)), 0);
  pbl_test_assert_eq(prv_feed(true, 6), 0);
  pbl_test_assert_eq(prv_feed(false, FRAMES(100)), 0);
  pbl_test_assert_eq(prv_feed(true, 9), 0);
  pbl_test_assert_eq(s_speech_at, 9);
  pbl_test_assert_eq(prv_feed(false, FRAMES(5000)), FRAMES(2000));
}

PBL_TEST(speech_end, bursts_far_apart_do_not_arm) {
  for (int i = 0; i < 5; i++) {
    pbl_test_assert_eq(prv_feed(true, 6), 0);
    pbl_test_assert_eq(prv_feed(false, FRAMES(2000)), 0);
  }
  pbl_test_assert_eq(prv_feed(false, FRAMES(5000)), 0);
}

PBL_TEST(speech_end, pause_restarts_the_wait) {
  pbl_test_assert_eq(prv_feed(true, FRAMES(1000)), 0);
  pbl_test_assert_eq(prv_feed(false, FRAMES(1500)), 0);
  pbl_test_assert_eq(prv_feed(true, FRAMES(500)), 0);
  pbl_test_assert_eq(prv_feed(false, FRAMES(5000)), FRAMES(2000));
}

PBL_TEST(speech_end, out_of_memory_never_ends) {
  speech_end_deinit(&s_end);
  pbl_test_assert_eq(fvad_free_fake.call_count, 1);

  fvad_new_fake.return_val = nullptr;
  pbl_test_assert(!speech_end_init(&s_end));
  pbl_test_assert_eq(prv_feed(true, FRAMES(1000)), 0);
  pbl_test_assert_eq(prv_feed(false, FRAMES(5000)), 0);
  pbl_test_assert_eq(fvad_process_fake.call_count, 0);
}
