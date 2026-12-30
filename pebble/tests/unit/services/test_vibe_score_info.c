/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/services/vibes/vibe_score_info.h>
#include <resource/resource_ids.auto.h>
// stub
#include <string.h>

// unit test code
PBL_TEST_SETUP(vibe_score_info) {
}

PBL_TEST_TEARDOWN(vibe_score_info) {
}

PBL_TEST(vibe_score_info, get_resource_id_returns_correct_resource) {
  pbl_test_assert_eq(vibe_score_info_get_resource_id(VibeScoreId_Pulse),
                     RESOURCE_ID_VIBE_SCORE_PULSE);
}

PBL_TEST(vibe_score_info, get_resource_id_returns_invalid_for_invalid_score) {
  pbl_test_assert_eq(vibe_score_info_get_resource_id(VibeScoreId_Invalid), RESOURCE_ID_INVALID);
}

PBL_TEST(vibe_score_info, get_name_returns_correct_name) {
  pbl_test_assert(strcmp(vibe_score_info_get_name(VibeScoreId_Reveille), "Reveille") == 0);
}

PBL_TEST(vibe_score_info, get_name_returns_empty_string_for_invalid_score) {
  pbl_test_assert(strcmp(vibe_score_info_get_name(VibeScoreId_Invalid), "") == 0);
}

static void prv_test_cycle_next(VibeClient client, const VibeScoreId scores[], size_t scores_size,
                                VibeScoreId starting_score, int curr_score_index) {
  VibeScoreId curr_score = starting_score;
  while (
      (curr_score = vibe_score_info_cycle_next(client, curr_score), curr_score != starting_score)) {
    curr_score_index = (curr_score_index + 1) % scores_size;
    pbl_test_assert_eq(scores[curr_score_index], curr_score);
  }
}

PBL_TEST(vibe_score_info, cycle_next_notifications) {
  const VibeScoreId notification_scores[] = {
    VibeScoreId_Disabled,
    VibeScoreId_StandardShortPulseLow,
    VibeScoreId_StandardShortPulseHigh,
    VibeScoreId_Pulse,
    VibeScoreId_NudgeNudge,
    VibeScoreId_Jackhammer,
    VibeScoreId_Mario,
    VibeScoreId_DoublePulseMedium,
    VibeScoreId_PebbleMorse,
    VibeScoreId_Heartbeat,
    VibeScoreId_DoubleTap,
    VibeScoreId_Wave,
    VibeScoreId_Imperial,
  };

  prv_test_cycle_next(VibeClient_Notifications, notification_scores, 13, VibeScoreId_Pulse, 3);
}

PBL_TEST(vibe_score_info, cycle_next_calls) {
  const VibeScoreId call_scores[] = {
    VibeScoreId_Disabled,
    VibeScoreId_StandardLongPulseLow,
    VibeScoreId_StandardLongPulseHigh,
    VibeScoreId_Pulse,
    VibeScoreId_NudgeNudge,
    VibeScoreId_Jackhammer,
    VibeScoreId_Mario,
    VibeScoreId_DoublePulseMedium,
    VibeScoreId_PebbleMorse,
    VibeScoreId_Heartbeat,
    VibeScoreId_DoubleTap,
    VibeScoreId_Wave,
    VibeScoreId_Imperial,
  };

  prv_test_cycle_next(VibeClient_PhoneCalls, call_scores, 13, VibeScoreId_Jackhammer, 5);
}

PBL_TEST(vibe_score_info, cycle_next_alarms) {
  const VibeScoreId alarm_scores[] = {
    VibeScoreId_StandardLongPulseLow,
    VibeScoreId_StandardLongPulseHigh,
    VibeScoreId_Pulse,
    VibeScoreId_NudgeNudge,
    VibeScoreId_Jackhammer,
    VibeScoreId_Reveille,
    VibeScoreId_Mario,
    VibeScoreId_Gentle,
    VibeScoreId_DoublePulseMedium,
    VibeScoreId_PebbleMorse,
    VibeScoreId_Heartbeat,
    VibeScoreId_DoubleTap,
    VibeScoreId_Wave,
    VibeScoreId_Imperial,
  };

  prv_test_cycle_next(VibeClient_Alarms, alarm_scores, 14, VibeScoreId_NudgeNudge, 3);
}

PBL_TEST(vibe_score_info, get_ids_for_client_alarms) {
  const VibeScoreId expected[] = {
    VibeScoreId_StandardLongPulseLow,
    VibeScoreId_StandardLongPulseHigh,
    VibeScoreId_Pulse,
    VibeScoreId_NudgeNudge,
    VibeScoreId_Jackhammer,
    VibeScoreId_Reveille,
    VibeScoreId_Mario,
    VibeScoreId_Gentle,
    VibeScoreId_DoublePulseMedium,
    VibeScoreId_PebbleMorse,
    VibeScoreId_Heartbeat,
    VibeScoreId_DoubleTap,
    VibeScoreId_Wave,
    VibeScoreId_Imperial,
  };
  const unsigned int expected_count = sizeof(expected) / sizeof(expected[0]);

  pbl_test_assert_eq(vibe_score_info_get_ids_for_client(VibeClient_Alarms, nullptr, 0),
                     expected_count);

  VibeScoreId ids[20];
  pbl_test_assert_eq(vibe_score_info_get_ids_for_client(VibeClient_Alarms, ids, 20),
                     expected_count);
  for (unsigned int i = 0; i < expected_count; i++) {
    pbl_test_assert_eq(ids[i], expected[i]);
  }
}

PBL_TEST(vibe_score_info, get_ids_for_client_truncates) {
  VibeScoreId ids[3] = {VibeScoreId_Invalid, VibeScoreId_Invalid, VibeScoreId_Invalid};
  pbl_test_assert_eq(vibe_score_info_get_ids_for_client(VibeClient_Notifications, ids, 2), 13);
  pbl_test_assert_eq(ids[0], VibeScoreId_Disabled);
  pbl_test_assert_eq(ids[1], VibeScoreId_StandardShortPulseLow);
  pbl_test_assert_eq(ids[2], VibeScoreId_Invalid);
}

PBL_TEST(vibe_score_info, is_valid_true_for_valid_score) {
  pbl_test_assert(vibe_score_info_is_valid(VibeScoreId_Pulse));
}

PBL_TEST(vibe_score_info, is_valid_false_for_invalid_source_id) {
  pbl_test_assert(!vibe_score_info_is_valid(VibeScoreId_Invalid));
}
