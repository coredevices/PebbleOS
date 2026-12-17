/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "speech_end.h"

#include <fvad.h>
#include <pbl_test.h>

// 20 ms of 16 kHz PCM. One impulse triggers a detection and three hangover frames.
static const int16_t s_click[320] = {8000};
static const int16_t s_silence[320] = {0};
static int16_t s_tone[320];
static SpeechEnd s_end;

PBL_TEST_SETUP(speech_end_fvad) {
  // A 400 Hz square wave keeps the detector active
  for (int i = 0; i < 320; i++) {
    s_tone[i] = (i % 40 < 20) ? 8000 : -8000;
  }
  pbl_test_assert(speech_end_init(&s_end));
}

PBL_TEST_TEARDOWN(speech_end_fvad) {
  speech_end_deinit(&s_end);
}

PBL_TEST(speech_end_fvad, click_is_four_speech_frames) {
  Fvad *vad = fvad_new();
  pbl_test_assert(vad != nullptr);
  pbl_test_assert_eq(fvad_set_mode(vad, 3), 0);
  pbl_test_assert_eq(fvad_set_sample_rate(vad, 16000), 0);

  pbl_test_assert_eq(fvad_process(vad, s_click, 320), 1);
  for (int i = 0; i < 3; i++) {
    pbl_test_assert_eq(fvad_process(vad, s_silence, 320), 1);
  }
  pbl_test_assert_eq(fvad_process(vad, s_silence, 320), 0);
  fvad_free(vad);
}

PBL_TEST(speech_end_fvad, clicks_do_not_arm) {
  for (int i = 0; i < 4; i++) {
    pbl_test_assert_eq(speech_end_process(&s_end, s_click, 320), SpeechEndResultNone);
    for (int j = 0; j < 15; j++) {
      pbl_test_assert_eq(speech_end_process(&s_end, s_silence, 320), SpeechEndResultNone);
    }
  }
}

//! @return how many frames after the tone the speech ended
static int prv_frames_to_end(bool click) {
  bool heard = false;
  for (int i = 0; i < 20; i++) {
    heard |= speech_end_process(&s_end, s_tone, 320) == SpeechEndResultSpeech;
  }
  pbl_test_assert(heard);

  for (int i = 1; i < 500; i++) {
    const int16_t *frame = (click && i == 50) ? s_click : s_silence;
    if (speech_end_process(&s_end, frame, 320) == SpeechEndResultEnd) {
      return i;
    }
  }
  return 0;
}

PBL_TEST(speech_end_fvad, click_does_not_restart_the_wait) {
  const int frames = prv_frames_to_end(false);
  pbl_test_assert(frames > 50);

  speech_end_deinit(&s_end);
  pbl_test_assert(speech_end_init(&s_end));
  pbl_test_assert_eq(prv_frames_to_end(true), frames);
}
