/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "speech_end.h"

#include <fvad.h>
#include <pebble/services/mic_manager.h>

#define FRAME_MS 20U
// Speech that has to be heard in total before an end is looked for
#define MIN_SPEECH_FRAMES (300U / FRAME_MS)
// Quiet after speech that ends it: a speaker pausing to think is not done
#define TRAIL_FRAMES (2000U / FRAME_MS)
// Speech frames in a row that count as speech: more than a click with its hangover
#define RESUME_FRAMES 6U
// Most aggressive mode: the one that least takes noise for speech
#define VAD_MODE 3

bool speech_end_init(SpeechEnd *end) {
  *end = (SpeechEnd){.vad = fvad_new()};
  if (end->vad == NULL) {
    return false;
  }
  (void)fvad_set_mode(end->vad, VAD_MODE);
  (void)fvad_set_sample_rate(end->vad, MIC_MANAGER_SAMPLE_RATE);
  return true;
}

void speech_end_deinit(SpeechEnd *end) {
  if (end->vad != NULL) {
    fvad_free(end->vad);
    end->vad = NULL;
  }
}

SpeechEndResult speech_end_process(SpeechEnd *end, const int16_t *samples, size_t count) {
  if (end->vad == NULL || end->ended) {
    return SpeechEndResultNone;
  }

  const int speech = fvad_process(end->vad, samples, count);
  if (speech < 0) {
    // Not a frame it takes
    return SpeechEndResultNone;
  }
  if (speech == 1) {
    end->run++;
    if (end->run < RESUME_FRAMES) {
      // Speech may be resuming: the next frames tell
      return SpeechEndResultNone;
    }
    end->quiet = 0;
    if (end->armed) {
      return SpeechEndResultNone;
    }
    // Pauses between words do not reset it
    end->heard += end->run == RESUME_FRAMES ? RESUME_FRAMES : 1U;
    end->armed = end->heard >= MIN_SPEECH_FRAMES;
    return end->armed ? SpeechEndResultSpeech : SpeechEndResultNone;
  }

  // A burst too short to be speech was quiet after all
  end->quiet += (end->run < RESUME_FRAMES ? end->run : 0U) + 1U;
  end->run = 0;
  if (!end->armed && end->quiet >= TRAIL_FRAMES) {
    // Noise bursts far apart do not add up to speech
    end->heard = 0;
  }
  end->ended = end->armed && end->quiet >= TRAIL_FRAMES;
  return end->ended ? SpeechEndResultEnd : SpeechEndResultNone;
}
