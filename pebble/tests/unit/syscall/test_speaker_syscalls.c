/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_pebble_tasks.h"
#include "stubs_syscall_internal.h"

#include <string.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/services/speaker/limits.h>
#include <pebble/services/speaker/note_sequence.h>
#include <pebble/services/speaker/speaker_pcm_format.h>
#include <pebble/services/speaker/speaker_service.h>
#include <pebble/services/speaker/track.h>
#include <pebble/syscall/syscall.h>

DEFINE_FFF_GLOBALS;

FAKE_VALUE_FUNC(bool, speaker_service_play_note_seq_owned, const SpeakerNote *, uint32_t,
                SpeakerPriority, uint8_t, PebbleTask);
FAKE_VALUE_FUNC(bool, speaker_service_play_tone_owned, uint16_t, uint16_t, uint8_t, uint8_t,
                SpeakerPriority, uint8_t, PebbleTask);
FAKE_VALUE_FUNC(bool, speaker_service_stream_open_owned, SpeakerPriority, uint8_t, SpeakerPcmFormat,
                PebbleTask);
FAKE_VALUE_FUNC(uint32_t, speaker_service_stream_write_owned, PebbleTask, const void *, uint32_t);
FAKE_VALUE_FUNC(uint32_t, speaker_service_stream_write, const void *, uint32_t);
FAKE_VOID_FUNC(speaker_service_stream_close_owned, PebbleTask);
FAKE_VOID_FUNC(speaker_service_stream_close);
FAKE_VOID_FUNC(speaker_service_stop_owned, PebbleTask);
FAKE_VOID_FUNC(speaker_service_stop);
FAKE_VOID_FUNC(speaker_service_set_volume_owned, PebbleTask, uint8_t);
FAKE_VOID_FUNC(speaker_service_set_volume, uint8_t);
FAKE_VALUE_FUNC(SpeakerState, speaker_service_get_state);
FAKE_VOID_FUNC(speaker_service_register_finish, PebbleTask);
FAKE_VALUE_FUNC(bool, speaker_service_is_muted);

#define FAKES(FAKE)                         \
  FAKE(speaker_service_play_note_seq_owned) \
  FAKE(speaker_service_play_tone_owned)     \
  FAKE(speaker_service_stream_open_owned)   \
  FAKE(speaker_service_stream_write_owned)  \
  FAKE(speaker_service_stream_write)        \
  FAKE(speaker_service_stream_close_owned)  \
  FAKE(speaker_service_stream_close)        \
  FAKE(speaker_service_stop_owned)          \
  FAKE(speaker_service_stop)                \
  FAKE(speaker_service_set_volume_owned)    \
  FAKE(speaker_service_set_volume)          \
  FAKE(speaker_service_get_state)           \
  FAKE(speaker_service_register_finish)     \
  FAKE(speaker_service_is_muted)

static bool s_from_user;

bool arch_syscall_returns_to_user(void *ret_addr) {
  return s_from_user;
}

// What speaker_service_play_tracks_owned() was given, copied while the call lasts.
static SpeakerTrack s_played_tracks[SPEAKER_MAX_TRACKS];
static SpeakerSample s_played_samples[SPEAKER_MAX_TRACKS];
static const SpeakerTrack *s_played_tracks_ptr;
static uint32_t s_played_num_tracks;
static SpeakerPriority s_played_priority;
static int s_num_played_tracks;

bool speaker_service_play_tracks_owned(const SpeakerTrack *tracks, uint32_t num_tracks,
                                       SpeakerPriority pri, uint8_t vol, PebbleTask owner) {
  pbl_test_assert_le(num_tracks, SPEAKER_MAX_TRACKS);
  s_played_tracks_ptr = tracks;
  s_played_num_tracks = num_tracks;
  s_played_priority = pri;
  for (uint32_t i = 0; i < num_tracks; i++) {
    s_played_tracks[i] = tracks[i];
    if (tracks[i].sample) {
      s_played_samples[i] = *tracks[i].sample;
    }
  }
  s_num_played_tracks++;
  return true;
}

static SpeakerNote s_notes[4];
static uint8_t s_pcm[64];

PBL_TEST_SETUP(speaker_syscalls) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  stubs_syscall_init();
  stub_pebble_tasks_set_current(PebbleTask_App);
  s_from_user = true;
  s_num_played_tracks = 0;
  s_played_tracks_ptr = nullptr;
}

PBL_TEST(speaker_syscalls, note_seq) {
  speaker_service_play_note_seq_owned_fake.return_val = true;
  pbl_test_assert(sys_speaker_play_note_seq(s_notes, 4, SpeakerPriorityCritical, 80));
  pbl_test_assert_ptr_eq(speaker_service_play_note_seq_owned_fake.arg0_val, s_notes);
  pbl_test_assert_eq(speaker_service_play_note_seq_owned_fake.arg1_val, 4);
  // Apps only get the app priority.
  pbl_test_assert_eq(speaker_service_play_note_seq_owned_fake.arg2_val, SpeakerPriorityApp);
  pbl_test_assert_eq(speaker_service_play_note_seq_owned_fake.arg3_val, 80);
  pbl_test_assert_eq(speaker_service_play_note_seq_owned_fake.arg4_val, PebbleTask_App);

  s_from_user = false;
  stub_pebble_tasks_set_current(PebbleTask_Main);
  sys_speaker_play_note_seq(s_notes, 4, SpeakerPriorityCritical, 80);
  pbl_test_assert_eq(speaker_service_play_note_seq_owned_fake.arg2_val, SpeakerPriorityCritical);
  sys_speaker_play_note_seq(s_notes, 4, SpeakerPriorityCritical + 1, 80);
  pbl_test_assert_eq(speaker_service_play_note_seq_owned_fake.arg2_val, SpeakerPriorityApp);
}

PBL_TEST(speaker_syscalls, note_seq_rejected) {
  pbl_test_assert_panic(sys_speaker_play_note_seq(s_notes, SPEAKER_MAX_NOTES + 1, 0, 0));
  assert_syscall_failed();
  stubs_syscall_init();
  pbl_test_assert_panic(sys_speaker_play_note_seq(nullptr, 1, 0, 0));
  assert_syscall_failed();
  stubs_syscall_init();
  // A count whose size overflows.
  pbl_test_assert_panic(sys_speaker_play_note_seq(s_notes, UINT32_MAX, 0, 0));
  assert_syscall_failed();
  pbl_test_assert_eq(speaker_service_play_note_seq_owned_fake.call_count, 0);
}

PBL_TEST(speaker_syscalls, tone) {
  pbl_test_assert(!sys_speaker_play_tone(440, 100, SpeakerWaveformCount - 1, 127,
                                         SpeakerPriorityNotification, 50));
  pbl_test_assert_eq(speaker_service_play_tone_owned_fake.arg0_val, 440);
  pbl_test_assert_eq(speaker_service_play_tone_owned_fake.arg1_val, 100);
  pbl_test_assert_eq(speaker_service_play_tone_owned_fake.arg3_val, 127);
  pbl_test_assert_eq(speaker_service_play_tone_owned_fake.arg4_val, SpeakerPriorityApp);

  s_from_user = false;
  sys_speaker_play_tone(440, 100, 0, 0, SpeakerPriorityNotification, 50);
  pbl_test_assert_eq(speaker_service_play_tone_owned_fake.arg4_val, SpeakerPriorityNotification);
}

PBL_TEST(speaker_syscalls, tone_rejected) {
  pbl_test_assert_panic(sys_speaker_play_tone(440, 100, SpeakerWaveformCount, 0, 0, 0));
  assert_syscall_failed();
  stubs_syscall_init();
  pbl_test_assert_panic(sys_speaker_play_tone(440, 100, 0, 128, 0, 0));
  assert_syscall_failed();
  pbl_test_assert_eq(speaker_service_play_tone_owned_fake.call_count, 0);
}

PBL_TEST(speaker_syscalls, tracks_copied) {
  SpeakerSample sample = {.data = s_pcm, .num_bytes = sizeof(s_pcm)};
  SpeakerTrack tracks[2] = {
    {.notes = s_notes, .num_notes = 4, .sample = &sample},
    {.notes = s_notes, .num_notes = 2},
  };
  pbl_test_assert(sys_speaker_play_tracks(tracks, 2, SpeakerPriorityCritical, 70));
  pbl_test_assert_eq(s_played_num_tracks, 2);
  pbl_test_assert_eq(s_played_priority, SpeakerPriorityApp);
  // The kernel plays its own copy of the tables, so the app cannot resize them meanwhile.
  pbl_test_assert(s_played_tracks_ptr != tracks);
  pbl_test_assert(s_played_tracks[0].sample != &sample);
  pbl_test_assert_ptr_eq(s_played_tracks[0].notes, s_notes);
  pbl_test_assert_eq(s_played_samples[0].num_bytes, sizeof(s_pcm));
  pbl_test_assert_ptr_eq(s_played_samples[0].data, s_pcm);
  pbl_test_assert_ptr_eq(s_played_tracks[1].sample, nullptr);
}

PBL_TEST(speaker_syscalls, tracks_privileged) {
  SpeakerTrack tracks[1] = {{.notes = s_notes, .num_notes = 4}};
  s_from_user = false;
  sys_speaker_play_tracks(tracks, 1, SpeakerPriorityCritical, 70);
  pbl_test_assert_ptr_eq(s_played_tracks_ptr, tracks);
  pbl_test_assert_eq(s_played_priority, SpeakerPriorityCritical);
}

static void prv_check_tracks_rejected(const SpeakerTrack *tracks, uint32_t num_tracks) {
  stubs_syscall_init();
  pbl_test_assert_panic(sys_speaker_play_tracks(tracks, num_tracks, 0, 0));
  assert_syscall_failed();
  pbl_test_assert_eq(s_num_played_tracks, 0);
}

PBL_TEST(speaker_syscalls, tracks_rejected) {
  SpeakerTrack tracks[SPEAKER_MAX_TRACKS + 1] = {};
  for (size_t i = 0; i < SPEAKER_MAX_TRACKS + 1; i++) {
    tracks[i] = (SpeakerTrack){.notes = s_notes, .num_notes = 1};
  }
  prv_check_tracks_rejected(tracks, 0);
  prv_check_tracks_rejected(tracks, SPEAKER_MAX_TRACKS + 1);
  prv_check_tracks_rejected(nullptr, 1);

  tracks[0].num_notes = 0;
  prv_check_tracks_rejected(tracks, 1);
  tracks[0].num_notes = SPEAKER_MAX_NOTES + 1;
  prv_check_tracks_rejected(tracks, 1);
  tracks[0] = (SpeakerTrack){.notes = nullptr, .num_notes = 1};
  prv_check_tracks_rejected(tracks, 1);
}

PBL_TEST(speaker_syscalls, tracks_samples_rejected) {
  SpeakerSample empty = {.data = s_pcm, .num_bytes = 0};
  SpeakerSample no_data = {.data = nullptr, .num_bytes = 4};
  SpeakerSample big = {.data = s_pcm, .num_bytes = SPEAKER_MAX_SAMPLE_BYTES_TOTAL / 2 + 1};
  SpeakerTrack tracks[2] = {
    {.notes = s_notes, .num_notes = 1, .sample = &empty},
    {.notes = s_notes, .num_notes = 1, .sample = &big},
  };
  prv_check_tracks_rejected(tracks, 1);
  tracks[0].sample = &no_data;
  prv_check_tracks_rejected(tracks, 1);

  // The samples together must fit the limit.
  tracks[0].sample = &big;
  prv_check_tracks_rejected(tracks, 2);
}

PBL_TEST(speaker_syscalls, stream) {
  speaker_service_stream_open_owned_fake.return_val = true;
  pbl_test_assert(sys_speaker_stream_open(SpeakerPriorityCritical, 60, SpeakerPcmFormatCount));
  pbl_test_assert_eq(speaker_service_stream_open_owned_fake.arg0_val, SpeakerPriorityApp);
  pbl_test_assert_eq(speaker_service_stream_open_owned_fake.arg2_val, SpeakerPcmFormat_16kHz_16bit);

  s_from_user = false;
  sys_speaker_stream_open(SpeakerPriorityNotification, 60, 0);
  pbl_test_assert_eq(speaker_service_stream_open_owned_fake.arg0_val, SpeakerPriorityNotification);
  pbl_test_assert_eq(speaker_service_stream_open_owned_fake.arg2_val, 0);
}

PBL_TEST(speaker_syscalls, stream_write) {
  speaker_service_stream_write_owned_fake.return_val = 32;
  pbl_test_assert_eq(sys_speaker_stream_write(s_pcm, 32), 32);
  pbl_test_assert_eq(speaker_service_stream_write_owned_fake.arg0_val, PebbleTask_App);
  pbl_test_assert_ptr_eq(speaker_service_stream_write_owned_fake.arg1_val, s_pcm);

  pbl_test_assert_panic(sys_speaker_stream_write(s_pcm, 8193));
  assert_syscall_failed();
  stubs_syscall_init();
  pbl_test_assert_panic(sys_speaker_stream_write(nullptr, 1));
  assert_syscall_failed();
  pbl_test_assert_eq(speaker_service_stream_write_owned_fake.call_count, 1);

  s_from_user = false;
  speaker_service_stream_write_fake.return_val = 9000;
  pbl_test_assert_eq(sys_speaker_stream_write(s_pcm, 9000), 9000);
  pbl_test_assert_eq(speaker_service_stream_write_owned_fake.call_count, 1);
}

PBL_TEST(speaker_syscalls, control_owned_by_app) {
  sys_speaker_stream_close();
  sys_speaker_stop();
  sys_speaker_set_volume(30);
  pbl_test_assert_eq(speaker_service_stream_close_owned_fake.arg0_val, PebbleTask_App);
  pbl_test_assert_eq(speaker_service_stop_owned_fake.arg0_val, PebbleTask_App);
  pbl_test_assert_eq(speaker_service_set_volume_owned_fake.arg0_val, PebbleTask_App);
  pbl_test_assert_eq(speaker_service_set_volume_owned_fake.arg1_val, 30);
  pbl_test_assert_eq(speaker_service_stream_close_fake.call_count, 0);
  pbl_test_assert_eq(speaker_service_stop_fake.call_count, 0);
  pbl_test_assert_eq(speaker_service_set_volume_fake.call_count, 0);

  s_from_user = false;
  sys_speaker_stream_close();
  sys_speaker_stop();
  sys_speaker_set_volume(40);
  pbl_test_assert_eq(speaker_service_stream_close_fake.call_count, 1);
  pbl_test_assert_eq(speaker_service_stop_fake.call_count, 1);
  pbl_test_assert_eq(speaker_service_set_volume_fake.arg0_val, 40);
}

PBL_TEST(speaker_syscalls, state) {
  speaker_service_get_state_fake.return_val = SpeakerStateDraining;
  pbl_test_assert_eq(sys_speaker_get_state(), SpeakerStateDraining);
  speaker_service_is_muted_fake.return_val = true;
  pbl_test_assert(sys_speaker_is_muted());
  stub_pebble_tasks_set_current(PebbleTask_Worker);
  sys_speaker_register_finish();
  pbl_test_assert_eq(speaker_service_register_finish_fake.arg0_val, PebbleTask_Worker);
}
