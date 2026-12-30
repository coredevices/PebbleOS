/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//! Detects that the user finished speaking: enough speech, then a long enough quiet. Frames are
//! 20 ms of 16 kHz mono audio.
typedef struct {
  struct Fvad *vad;
  uint16_t run;   //!< Speech frames in a row
  uint16_t quiet; //!< Frames since speech
  uint16_t heard; //!< Speech frames in total, until armed
  bool armed;     //!< Enough speech heard
  bool ended;
} SpeechEnd;

typedef enum {
  SpeechEndResultNone,
  SpeechEndResultSpeech, //!< Enough speech heard, reported once
  SpeechEndResultEnd,    //!< The speech ended, reported once
} SpeechEndResult;

//! @return false if out of memory; the detector then never reports an end
bool speech_end_init(SpeechEnd *end);

void speech_end_deinit(SpeechEnd *end);

SpeechEndResult speech_end_process(SpeechEnd *end, const int16_t *samples, size_t count);
