/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//! @addtogroup UI
//! @{

//! @addtogroup Speaker
//! \brief Controlling the speaker
//!
//! The Speaker API provides calls that let you play sounds through the watch's speaker.
//! You can play simple note sequences (melodies), single tones, or stream raw PCM audio.
//!
//! Note sequences are compact representations of melodies using MIDI-like note definitions,
//! supporting 4 basic waveforms: sine, square, triangle, and sawtooth.
//!
//! Raw PCM streaming allows apps to generate arbitrary audio in configurable formats.
//! @{

/** @brief Waveform used to synthesize a note. */
typedef enum {
  /** Sine wave. */
  SpeakerWaveformSine = 0,
  /** Square wave. */
  SpeakerWaveformSquare,
  /** Triangle wave. */
  SpeakerWaveformTriangle,
  /** Sawtooth wave. */
  SpeakerWaveformSawtooth,
  /** Number of waveforms. */
  SpeakerWaveformCount
} SpeakerWaveform;

/** @brief A single note in a sequence. */
typedef struct __attribute__((__packed__)) {
  /** MIDI note number (0-127, 60=C4). 0 = rest (silence). */
  uint8_t midi_note;
  /** SpeakerWaveform value. */
  uint8_t waveform;
  /** Note duration in ms (max 10000). */
  uint16_t duration_ms;
  /** Volume 0-127 (0 = use global volume). */
  uint8_t velocity;
  /** Reserved, set to 0. */
  uint8_t reserved;
} SpeakerNote;

/**
 * @brief PCM audio format for speaker streaming.
 *
 * Bit layout: bit0 = sample rate (0=8kHz, 1=16kHz), bit1 = bit depth (0=8-bit, 1=16-bit).
 * All formats are mono signed PCM (8-bit samples are signed [-128,127], not unsigned).
 */
typedef enum {
  /** 8kHz 8-bit signed (1 byte/sample) */
  SpeakerPcmFormat_8kHz_8bit = 0,
  /** 16kHz 8-bit signed (1 byte/sample) */
  SpeakerPcmFormat_16kHz_8bit = 1,
  /** 8kHz 16-bit signed little-endian (2 bytes/sample) */
  SpeakerPcmFormat_8kHz_16bit = 2,
  /** 16kHz 16-bit signed little-endian (2 bytes/sample) */
  SpeakerPcmFormat_16kHz_16bit = 3,
  /** Number of formats. */
  SpeakerPcmFormatCount
} SpeakerPcmFormat;

//! Speaker status
typedef enum {
  SpeakerStatusIdle = 0,
  SpeakerStatusPlaying,
  SpeakerStatusDraining,
} SpeakerStatus;

/** @brief Reason reported when speaker playback ends. */
typedef enum {
  /** Playback completed naturally */
  SpeakerFinishReasonDone = 0,
  /** Playback was stopped by the app */
  SpeakerFinishReasonStopped,
  /** Preempted by higher priority source */
  SpeakerFinishReasonPreempted,
  /** An error occurred */
  SpeakerFinishReasonError,
} SpeakerFinishReason;

//! Callback invoked when playback finishes.
//! @param reason Why playback ended
//! @param ctx User context
typedef void (*SpeakerFinishedCallback)(SpeakerFinishReason reason, void *ctx);

/** @brief A raw PCM sample that can be pitch-shifted when played by a track. */
typedef struct {
  /** Mono signed PCM in the given format. */
  const void *data;
  /** Size of data in bytes. */
  uint32_t num_bytes;
  /** Sample rate + bit depth (see SpeakerPcmFormat). */
  SpeakerPcmFormat format;
  /**
   * The MIDI note at which the sample plays unshifted (e.g. 60 = C4).
   * Notes above/below this value are produced by resampling.
   */
  uint8_t base_midi_note;
  /**
   * If true, the sample restarts from the beginning each time it runs out,
   * and keeps playing until the owning note's duration elapses.
   */
  bool loop;
} SpeakerSample;

/**
 * @brief A single monophonic voice.
 *
 * Multiple tracks are mixed together by speaker_play_tracks() to produce polyphony.
 */
typedef struct {
  /** Array of notes to play sequentially. */
  const SpeakerNote *notes;
  /** Length of the notes array. */
  uint32_t num_notes;
  /**
   * If non-NULL, notes are played by pitch-shifting this sample;
   * note.waveform is ignored. If NULL, notes use their waveform field.
   */
  const SpeakerSample *sample;
} SpeakerTrack;

#if defined(PBL_SDK_HEADERS)

//! Maximum number of notes in a single speaker_play_notes() call.
#define SPEAKER_MAX_NOTES 256

//! Maximum number of parallel tracks in a single speaker_play_tracks() call.
#define SPEAKER_MAX_TRACKS 4

//! Maximum total sample-data bytes across all tracks in one speaker_play_tracks()
//! call.
#define SPEAKER_MAX_SAMPLE_BYTES_TOTAL (16 * 1024)

#endif // PBL_SDK_HEADERS

//! Play a sequence of notes on the speaker.
//! @param notes Array of SpeakerNote structs defining the melody
//! @param num_notes Number of notes in the array (max SPEAKER_MAX_NOTES)
//! @param volume Playback volume (0-100)
//! @return true if playback started successfully
bool speaker_play_notes(const SpeakerNote *notes, uint32_t num_notes, uint8_t volume);

//! Play N monophonic tracks in parallel, mixed (polyphony).
//! @param tracks Array of track descriptors (notes + optional sample).
//! @param num_tracks Number of tracks. Must be >= 1 and <= SPEAKER_MAX_TRACKS.
//! @param volume Playback volume (0-100).
//! @return true if playback started successfully.
bool speaker_play_tracks(const SpeakerTrack *tracks, uint32_t num_tracks, uint8_t volume);

//! Play a single tone on the speaker (convenience wrapper).
//! @param frequency_hz Tone frequency in Hz
//! @param duration_ms Tone duration in milliseconds (max 10000)
//! @param volume Playback volume (0-100)
//! @param waveform Waveform to use
//! @return true if playback started successfully
bool speaker_play_tone(uint16_t frequency_hz, uint32_t duration_ms, uint8_t volume,
                       SpeakerWaveform waveform);

//! Open a raw PCM stream for app-generated audio.
//! @param format PCM format specifying sample rate and bit depth
//! @param volume Playback volume (0-100)
//! @return true if stream opened successfully
bool speaker_stream_open(SpeakerPcmFormat format, uint8_t volume);

//! Write PCM data to the open stream.
//! @param data Buffer of PCM data in the format specified at open
//! @param num_bytes Number of bytes to write
//! @return Number of bytes actually written (may be less if buffer is full)
uint32_t speaker_stream_write(const void *data, uint32_t num_bytes);

//! Close the PCM stream. Buffered data will be played before stopping.
//! Completion is asynchronous; use speaker_stop() to cancel immediately.
void speaker_stream_close(void);

//! Stop any active speaker playback immediately.
void speaker_stop(void);

//! Set the speaker volume.
//! @param volume Volume level (0-100)
void speaker_set_volume(uint8_t volume);

//! Get the current speaker status.
//! @return Current SpeakerStatus
SpeakerStatus speaker_get_status(void);

//! Register a callback invoked when speaker playback ends.
//! The callback runs on the app task.
//! @param cb Callback to invoke, or NULL to unregister.
//! @param ctx User context passed back to cb.
void speaker_set_finish_callback(SpeakerFinishedCallback cb, void *ctx);

//! Check whether the speaker is currently muted system-wide. The watch can
//! mute the speaker either always-on (Settings → Sounds & Haptics) or for
//! the duration of Quiet Time (Settings → Quiet Time). Apps cannot
//! override the mute, but they can use this to adapt UI or skip long
//! sounds the user won't hear.
//! @return true if the speaker is currently muted
bool speaker_is_muted(void);

//! @} // group Speaker

//! @} // group UI
