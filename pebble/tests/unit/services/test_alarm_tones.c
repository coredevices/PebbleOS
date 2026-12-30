/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/services/alarms/alarm_tones.h>

static const AlarmTone s_all[] = {
  AlarmTone_Reveille, AlarmTone_Beacon, AlarmTone_Bell, AlarmTone_Chime
};

PBL_TEST(alarm_tones, every_tone_is_playable) {
  for (size_t t = 0; t < PBL_ARRAY_SIZE(s_all); t++) {
    const SpeakerNote *notes = nullptr;
    uint32_t count = 0;
    bool sounds = false;

    alarm_tones_get(s_all[t], &notes, &count);
    pbl_test_assert(notes != nullptr);
    pbl_test_assert_gt(count, 0);

    for (uint32_t i = 0; i < count; i++) {
      pbl_test_assert_le(notes[i].midi_note, 127);
      pbl_test_assert_gt(notes[i].duration_ms, 0);
      pbl_test_assert_le(notes[i].duration_ms, 10000);
      pbl_test_assert_lt(notes[i].waveform, SpeakerWaveformCount);
      // The global volume applies.
      pbl_test_assert_eq(notes[i].velocity, 0);
      pbl_test_assert_eq(notes[i].reserved, 0);
      sounds |= notes[i].midi_note != 0;
    }
    pbl_test_assert(sounds);
  }
}

PBL_TEST(alarm_tones, tones_and_names_differ) {
  for (size_t a = 0; a < PBL_ARRAY_SIZE(s_all); a++) {
    const char *name = alarm_tones_get_name(s_all[a]);

    pbl_test_assert(name != nullptr && name[0] != '\0');

    for (size_t b = a + 1; b < PBL_ARRAY_SIZE(s_all); b++) {
      const SpeakerNote *na;
      const SpeakerNote *nb;
      uint32_t ca;
      uint32_t cb;

      alarm_tones_get(s_all[a], &na, &ca);
      alarm_tones_get(s_all[b], &nb, &cb);
      pbl_test_assert(na != nb);
      pbl_test_assert(strcmp(name, alarm_tones_get_name(s_all[b])) != 0);
    }
  }
}

PBL_TEST(alarm_tones, names) {
  pbl_test_assert_str_eq(alarm_tones_get_name(AlarmTone_Reveille), "Reveille");
  pbl_test_assert_str_eq(alarm_tones_get_name(AlarmTone_Beacon), "Beacon");
  pbl_test_assert_str_eq(alarm_tones_get_name(AlarmTone_Bell), "Bell");
  pbl_test_assert_str_eq(alarm_tones_get_name(AlarmTone_Chime), "Chime");
}

PBL_TEST(alarm_tones, only_reveille_follows_a_vibe) {
  pbl_test_assert_eq(alarm_tones_get_paired_vibe(AlarmTone_Reveille), VibeScoreId_Reveille);
  pbl_test_assert_eq(alarm_tones_get_paired_vibe(AlarmTone_Beacon), VibeScoreId_Invalid);
  pbl_test_assert_eq(alarm_tones_get_paired_vibe(AlarmTone_Bell), VibeScoreId_Invalid);
  pbl_test_assert_eq(alarm_tones_get_paired_vibe(AlarmTone_Chime), VibeScoreId_Invalid);
}

PBL_TEST(alarm_tones, unknown_tone_falls_back_to_reveille) {
  const SpeakerNote *reveille;
  const SpeakerNote *notes;
  uint32_t reveille_count;
  uint32_t count;

  alarm_tones_get(AlarmTone_Reveille, &reveille, &reveille_count);

  alarm_tones_get((AlarmTone)PBL_ARRAY_SIZE(s_all), &notes, &count);
  pbl_test_assert_ptr_eq(notes, reveille);
  pbl_test_assert_eq(count, reveille_count);

  alarm_tones_get((AlarmTone)-1, &notes, &count);
  pbl_test_assert_ptr_eq(notes, reveille);

  pbl_test_assert_str_eq(alarm_tones_get_name((AlarmTone)200), "Reveille");
  pbl_test_assert_str_eq(alarm_tones_get_name((AlarmTone)-1), "Reveille");
  // Not laid out against any vibe, even though it plays as Reveille.
  pbl_test_assert_eq(alarm_tones_get_paired_vibe((AlarmTone)200), VibeScoreId_Invalid);
  pbl_test_assert_eq(alarm_tones_get_paired_vibe((AlarmTone)-1), VibeScoreId_Invalid);
}
