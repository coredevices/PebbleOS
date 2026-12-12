/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/apps/system/workout/utils.h>
#include <pebble/services/activity/activity.h>

// ---------------------------------------------------------------------------------------

// Stubs
///////////////////////////////////////////////////////////

bool workout_service_is_workout_type_supported(ActivitySessionType type) {
  return true;
}

// Fakes
///////////////////////////////////////////////////////////

static ActivitySession s_sessions[ACTIVITY_MAX_ACTIVITY_SESSIONS_COUNT];
static uint32_t s_num_sessions = 0;

static void prv_add_session(ActivitySession *session) {
  memcpy(&s_sessions[s_num_sessions++], session, sizeof(ActivitySession));
}

// ---------------------------------------------------------------------------------------
bool activity_get_sessions(uint32_t *session_entries, ActivitySession *sessions) {
  memcpy(sessions, s_sessions, s_num_sessions * sizeof(ActivitySession));
  *session_entries = s_num_sessions;
  return true;
}

// ---------------------------------------------------------------------------------------
PBL_TEST_SETUP(workout_utils) {
  s_num_sessions = 0;
}

PBL_TEST_TEARDOWN(workout_utils) {
}

// ---------------------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------------------
PBL_TEST(workout_utils, find_ongoing_activity_session) {
  bool found_session;

  // Check if it can handle NULL session
  found_session = workout_utils_find_ongoing_activity_session(nullptr);
  pbl_test_assert(!found_session);

  // Make sure there are no sessions
  pbl_test_assert_eq(s_num_sessions, 0);

  // Add a non-ongoing walk session
  prv_add_session(&(ActivitySession){
    .type = ActivitySessionType_Walk,
    .ongoing = false,
  });

  // Make sure the session was added
  pbl_test_assert_eq(s_num_sessions, 1);

  // Find the session we just added
  ActivitySession walk_session = {};
  found_session = workout_utils_find_ongoing_activity_session(&walk_session);

  // Made sure non-ongoing sessions are not returned
  pbl_test_assert(!found_session);

  // Add an ongoing run session
  prv_add_session(&(ActivitySession){
    .type = ActivitySessionType_Run,
    .ongoing = true,
  });

  // Make sure the session was added
  pbl_test_assert_eq(s_num_sessions, 2);

  // Find the session we just added
  ActivitySession run_session = {};
  found_session = workout_utils_find_ongoing_activity_session(&run_session);

  // Make sure the function returned true and the returned session is of type run
  pbl_test_assert(found_session);
  pbl_test_assert_eq(run_session.type, ActivitySessionType_Run);
}
