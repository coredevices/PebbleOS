/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/bluetooth/clients/ams.h>
#include <pbl/bluetooth/responsiveness.h>

#include <pbl_test.h>
#include <pebble/services/music.h>
#include <pebble/services/music_ams.h>
#include <pebble/services/music_internal.h>

// Stubs & Fakes
///////////////////////////////////////////////////////////

#include <fake_events.h>
#include <fake_gattc_service.h>
#include <fake_pbl_malloc.h>
#include <fake_pebble_tasks.h>
#include <fake_rtc.h>

static struct {
  enum pbl_bt_response_time_state state;
  uint16_t max_period_secs;
} s_last_request;

void pbl_bt_responsiveness_request(uint16_t conn_handle, struct pbl_bt_responsiveness_req *req,
                                   enum pbl_bt_response_time_state state,
                                   uint16_t max_period_secs) {
  s_last_request.state = state;
  s_last_request.max_period_secs = max_period_secs;
}

#define CONN_HANDLE 1

//! When set, callbacks for Main wait for prv_process_launcher_task_callback().
static bool s_defer_launcher_task_callbacks;
#define MAX_DEFERRED_CALLS 8
static struct {
  void (*callback)(void *data);
  void *data;
} s_deferred_calls[MAX_DEFERRED_CALLS];
static int s_num_deferred_calls;

void main_work_call(void (*callback)(void *data), void *data) {
  if (!s_defer_launcher_task_callbacks) {
    callback(data);
    return;
  }

  pbl_test_assert(s_num_deferred_calls < MAX_DEFERRED_CALLS);
  s_deferred_calls[s_num_deferred_calls].callback = callback;
  s_deferred_calls[s_num_deferred_calls].data = data;
  s_num_deferred_calls++;
}

//! Runs the calls deferred so far, in order. Calls they defer wait for the next run.
static void prv_process_launcher_task_callback(void) {
  const int n = s_num_deferred_calls;
  pbl_test_assert(n > 0);
  for (int i = 0; i < n; i++) {
    s_deferred_calls[i].callback(s_deferred_calls[i].data);
  }
  s_num_deferred_calls -= n;
  memmove(&s_deferred_calls[0], &s_deferred_calls[n],
          s_num_deferred_calls * sizeof(s_deferred_calls[0]));
}

// The peer
///////////////////////////////////////////////////////////

// The characteristics of the service, as the client has them.
enum {
  ChrRemoteCommand,
  ChrEntityUpdate,
  ChrEntityAttribute,
};

static uint8_t s_written_chr;
static uint8_t s_written[16];
static uint16_t s_written_len;
static int s_num_writes;
static int s_write_rc;

static int prv_handle_write(uint8_t chr, const uint8_t *data, uint16_t len) {
  if (s_write_rc != 0) {
    return s_write_rc;
  }
  pbl_test_assert(len <= sizeof(s_written));
  s_written_chr = chr;
  memcpy(s_written, data, len);
  s_written_len = len;
  s_num_writes++;
  return 0;
}

static void prv_assert_write(uint8_t chr, const uint8_t *data, uint16_t len) {
  pbl_test_assert_eq(s_num_writes, 1);
  pbl_test_assert_eq(s_written_chr, chr);
  pbl_test_assert_eq(s_written_len, len);
  pbl_test_assert_mem_eq(s_written, data, len);
  s_num_writes = 0;
}

static void prv_assert_no_write(void) {
  pbl_test_assert_eq(s_num_writes, 0);
}

// Tests: Discover AMS
///////////////////////////////////////////////////////////

static void prv_discover_ams(void) {
  fake_gattc_service_discovered(0);
}

static void prv_subscribed(int status) {
  fake_gattc_service_subscribed(ChrEntityUpdate, true, status);
}

static void prv_registered(int status) {
  fake_gattc_service_written(ChrEntityUpdate, status);
}

PBL_TEST(ams, discover_of_ams_should_subscribe_to_entity_update_characteristic) {
  // Subscribing fails: the service is not used.
  fake_gattc_service_set_subscribe_rc(-EIO);
  prv_discover_ams();
  pbl_test_assert_str_eq(music_get_connected_server_debug_name(), nullptr);

  // The service is found again, as after the phone's services changed:
  fake_gattc_service_set_subscribe_rc(0);
  prv_discover_ams();
  prv_subscribed(0);
  pbl_test_assert_str_eq(music_get_connected_server_debug_name(), ams_music_server_debug_name());
}

PBL_TEST(ams, connect_to_music_service_upon_subscribing_entity_update_characteristic) {
  prv_discover_ams();
  // Not connected yet (still need to subscribe):
  pbl_test_assert_str_eq(music_get_connected_server_debug_name(), nullptr);

  // Simulate successful subscription:
  prv_subscribed(0);

  // Music service should be connected now:
  pbl_test_assert_str_eq(music_get_connected_server_debug_name(), ams_music_server_debug_name());

  // The service moving will disconnect music service (until resubscribed):
  prv_discover_ams();
  pbl_test_assert_str_eq(music_get_connected_server_debug_name(), nullptr);
}

PBL_TEST(ams, dont_connect_music_service_if_subscribe_entity_update_characteristic_fails) {
  prv_discover_ams();

  // Simulate failed subscription:
  prv_subscribed(0x0E);

  // Not connected because subscription failed:
  pbl_test_assert_str_eq(music_get_connected_server_debug_name(), nullptr);
}

PBL_TEST(ams, update_characteristics_ams_not_found) {
  // AMS Found:
  prv_discover_ams();
  prv_subscribed(0);
  pbl_test_assert_str_eq(music_get_connected_server_debug_name(), ams_music_server_debug_name());
  // AMS Disappeared:
  fake_gattc_service_discovered(-ENOENT);
  // Verify ams.c is no longer the music server:
  pbl_test_assert_str_eq(music_get_connected_server_debug_name(), nullptr);
}

// Tests: Register for Entity Updates
///////////////////////////////////////////////////////////

static const uint8_t s_register_player_entity[] = {
  0x00,
  // Apple bug #21283910
  // See ams.c, prv_get_registration_cmd_for_entity
  // 0x00,
  0x01, 0x02
};

static const uint8_t s_register_queue_entity[] = {0x01, 0x00, 0x01, 0x02, 0x03};

static const uint8_t s_register_track_entity[] = {0x02, 0x00, 0x01, 0x02, 0x03};

PBL_TEST(ams, register_for_entity_updates) {
  prv_discover_ams();

  pbl_test_assert(!ams_is_registered_for_all_entity_updates());

  // Simulate successful subscription:
  prv_subscribed(0);

  // Expect to have written the command to register for the Player entity:
  prv_assert_write(ChrEntityUpdate, s_register_player_entity, sizeof(s_register_player_entity));
  prv_registered(0);

  pbl_test_assert(!ams_is_registered_for_all_entity_updates());

  // Expect to have written the command to register for the Queue entity:
  prv_assert_write(ChrEntityUpdate, s_register_queue_entity, sizeof(s_register_queue_entity));
  prv_registered(0);

  pbl_test_assert(!ams_is_registered_for_all_entity_updates());

  // Expect to have written the command to register for the Track entity:
  prv_assert_write(ChrEntityUpdate, s_register_track_entity, sizeof(s_register_track_entity));
  prv_registered(0);

  pbl_test_assert(ams_is_registered_for_all_entity_updates());

  // After the service moved, the registration needs to happen again
  prv_discover_ams();
  pbl_test_assert(!ams_is_registered_for_all_entity_updates());
}

PBL_TEST(ams, register_for_entity_updates_restarts_when_the_service_moves) {
  prv_discover_ams();
  prv_subscribed(0);
  prv_assert_write(ChrEntityUpdate, s_register_player_entity, sizeof(s_register_player_entity));

  // The service moves while the registration is under way; its answer comes late:
  prv_discover_ams();
  prv_registered(0);
  prv_assert_no_write();

  prv_subscribed(0);
  prv_assert_write(ChrEntityUpdate, s_register_player_entity, sizeof(s_register_player_entity));
  prv_registered(0);
  prv_assert_write(ChrEntityUpdate, s_register_queue_entity, sizeof(s_register_queue_entity));
}

PBL_TEST(ams, register_for_entity_updates_retry_if_out_of_resources) {
  prv_discover_ams();

  // Simulate not having enough resources to process the request:
  s_write_rc = -ENOMEM;
  s_defer_launcher_task_callbacks = true;

  // Simulate successful subscription:
  prv_subscribed(0);
  prv_process_launcher_task_callback();

  // Nothing should have been written because out of resources:
  prv_assert_no_write();

  // Resources come available again:
  s_write_rc = 0;

  // Simulate processing the callback to retry:
  prv_process_launcher_task_callback();

  // Expect to have written the command to register for the Player entity:
  prv_assert_write(ChrEntityUpdate, s_register_player_entity, sizeof(s_register_player_entity));
  s_defer_launcher_task_callbacks = false;
  prv_registered(0);
}

static const MusicServerImplementation s_dummy_server_implementation = {};
static void prv_set_dummy_server_connected(bool connected) {
  music_set_connected_server(&s_dummy_server_implementation, connected /* connected */);
}

PBL_TEST(ams, dont_register_if_another_music_server_is_already_connected) {
  prv_discover_ams();
  // Not connected yet (still need to subscribe):
  pbl_test_assert_str_eq(music_get_connected_server_debug_name(), nullptr);

  prv_set_dummy_server_connected(true /* connected */);

  // Simulate successful subscription:
  prv_subscribed(0);

  // Nothing should have been written, because there's already a music server connected.
  prv_assert_no_write();

  // Clean up after ourselves:
  prv_set_dummy_server_connected(false /* connected */);
}

// Tests: Sending Remote Commands
///////////////////////////////////////////////////////////

static void prv_connect_ams(void) {
  prv_discover_ams();

  // Simulate successful subscription:
  prv_subscribed(0);

  // Simulate successful write responses (for the Entity Update registration write requests):
  prv_registered(0);
  prv_registered(0);
  prv_registered(0);

  pbl_test_assert(ams_is_registered_for_all_entity_updates());

  s_num_writes = 0;
}

static uint8_t prv_ams_command_for_music_command(MusicCommand command) {
  switch (command) {
    case MusicCommandPlay:
      return 0x00;
    case MusicCommandPause:
      return 0x01;
    case MusicCommandTogglePlayPause:
      return 0x02;
    case MusicCommandNextTrack:
      return 0x03;
    case MusicCommandPreviousTrack:
      return 0x04;
    case MusicCommandVolumeUp:
      return 0x05;
    case MusicCommandVolumeDown:
      return 0x06;
    case MusicCommandAdvanceRepeatMode:
      return 0x07;
    case MusicCommandAdvanceShuffleMode:
      return 0x08;
    case MusicCommandSkipForward:
      return 0x09;
    case MusicCommandSkipBackward:
      return 0x0A;
    case MusicCommandLike:
      return 0x0B;
    case MusicCommandDislike:
      return 0x0C;
    case MusicCommandBookmark:
      return 0x0D;
    default:
      pbl_test_assert(false);
      return 0xFF;
  }
}

PBL_TEST(ams, send_remote_command) {
  prv_connect_ams();

  // Exercise all MusicCommand types (currently they are all supported):
  for (MusicCommand music_cmd = 0; music_cmd < NumMusicCommand; ++music_cmd) {
    music_command_send(music_cmd);

    const uint8_t ams_cmd = prv_ams_command_for_music_command(music_cmd);
    prv_assert_write(ChrRemoteCommand, &ams_cmd, sizeof(ams_cmd));

    // Simulate receiving the response:
    fake_gattc_service_written(ChrRemoteCommand, 0);
  }

  // Invalid/Unsupported command:
  music_command_send(NumMusicCommand);
  prv_assert_no_write();
}

PBL_TEST(ams, send_remote_command_non_main_task) {
  prv_connect_ams();

  // Simulate Music app calling music_command_send():
  stub_pebble_tasks_set_current(PebbleTask_App);
  s_defer_launcher_task_callbacks = true;
  music_command_send(MusicCommandPlay);

  // Process the Main callback:
  stub_pebble_tasks_set_current(PebbleTask_Main);
  prv_process_launcher_task_callback();

  const uint8_t ams_cmd = prv_ams_command_for_music_command(MusicCommandPlay);
  prv_assert_write(ChrRemoteCommand, &ams_cmd, sizeof(ams_cmd));
}

PBL_TEST(ams, send_remote_command_non_main_task_then_disconnect) {
  prv_connect_ams();

  // Simulate Music app calling music_command_send():
  stub_pebble_tasks_set_current(PebbleTask_App);
  s_defer_launcher_task_callbacks = true;
  music_command_send(MusicCommandPlay);

  // Simulate disconnecting:
  ams_destroy();

  // Process the Main callback:
  stub_pebble_tasks_set_current(PebbleTask_Main);
  prv_process_launcher_task_callback();

  // No crashes, no writes
  prv_assert_no_write();
}

// Tests: music_needs_user_to_start_playback_on_phone
///////////////////////////////////////////////////////////

PBL_TEST(ams, music_needs_user_to_start_playback_on_phone) {
  prv_connect_ams();

  // No metadata received yet, user needs to start playback on phone
  pbl_test_assert(music_needs_user_to_start_playback_on_phone());

  // Received metadata
  //  pbl_test_assert(!music_needs_user_to_start_playback_on_phone());

  // Metadata cleared
  pbl_test_assert(music_needs_user_to_start_playback_on_phone());
}

// Tests: music_request_..._latency
///////////////////////////////////////////////////////////

PBL_TEST(ams, music_request_low_latency_for_period) {
  prv_connect_ams();

  const uint32_t period_s = 1234;
  music_request_low_latency_for_period(period_s * 1000);
  pbl_test_assert_eq(s_last_request.state, PBL_BT_RESPONSE_TIME_MIN);
  pbl_test_assert_eq(s_last_request.max_period_secs, period_s);
}

// Tests: Receiving Player updates (the happy paths)
///////////////////////////////////////////////////////////

static void prv_receive_entity_update(const uint8_t *update, uint16_t update_length) {
  fake_gattc_service_notified(ChrEntityUpdate, update, update_length);
}

PBL_TEST(ams, receive_player_name_update) {
  prv_connect_ams();

  // 0000  00 00 00 4d 75 73 69 63                            ...Music
  uint8_t player_name_update[] = {
    0x00, 0x00, 0x00, 0x4d, 0x75, 0x73, 0x69, 0x63,
  };
  prv_receive_entity_update(player_name_update, sizeof(player_name_update));

  char player_name[MUSIC_BUFFER_LENGTH];
  pbl_test_assert(music_get_player_name(player_name));
  pbl_test_assert_str_eq(player_name, "Music");
}

PBL_TEST(ams, receive_player_playback_info_update) {
  prv_connect_ams();

  // Receive: playing, 200% playback rate, elapsed time 184.755s
  // 0000  00 01 00 31 2c 32 2e 30  2c 31 38 34 2e 37 35 35   ...1,2.0 ,184.755
  uint8_t playback_info_update[] = {
    0x00, 0x01, 0x00, 0x31, 0x2c, 0x32, 0x2e, 0x30, 0x2c, 0x31, 0x38, 0x34, 0x2e, 0x37, 0x35, 0x35,
  };
  prv_receive_entity_update(playback_info_update, sizeof(playback_info_update));

  pbl_test_assert_eq(music_get_playback_state(), MusicPlayStatePlaying);

  // music_get_pos relies on having a sensible track duration, so simulate receiving this too:
  // 02 03 00 33 31 39 2e 35  30 37                     ...319.5 07
  uint8_t track_duration_update[] = {
    0x02, 0x03, 0x00, 0x33, 0x31, 0x39, 0x2e, 0x35, 0x30, 0x37,
  };
  prv_receive_entity_update(track_duration_update, sizeof(track_duration_update));

  uint32_t track_pos_ms;
  uint32_t track_duration_ms;
  music_get_pos(&track_pos_ms, &track_duration_ms);
  pbl_test_assert_eq(track_pos_ms, 184755);
  pbl_test_assert_eq(track_duration_ms, 319507);

  pbl_test_assert_eq(music_get_playback_rate_percent(), 200);
}

PBL_TEST(ams, receive_player_playback_info_update_nulls) {
  prv_connect_ams();

  // Receive: paused, empty string, empty string
  // 0000  00 01 00 30 2c 2c                                  ...0,,
  uint8_t playback_info_update[] = {
    0x00, 0x01, 0x00, 0x30, 0x2c, 0x2c,
  };
  prv_receive_entity_update(playback_info_update, sizeof(playback_info_update));

  pbl_test_assert_eq(music_get_playback_state(), MusicPlayStatePaused);

  uint32_t track_pos_ms;
  uint32_t track_duration_ms;
  music_get_pos(&track_pos_ms, &track_duration_ms);
  pbl_test_assert_eq(track_pos_ms, 0);
  pbl_test_assert_eq(track_duration_ms, 0);

  pbl_test_assert_eq(music_get_playback_rate_percent(), 0);
}

PBL_TEST(ams, receive_player_volume_update) {
  prv_connect_ams();

  // Receive volume of 0.604925
  // 00 02 00 30 2e 36 30 34  39 32 35                  ...0.604 925
  uint8_t volume_update[] = {
    0x00, 0x02, 0x00, 0x30, 0x2e, 0x36, 0x30, 0x34, 0x39, 0x32, 0x35,
  };
  prv_receive_entity_update(volume_update, sizeof(volume_update));

  pbl_test_assert_eq(music_get_volume_percent(), 60);
}

// Tests: Receiving Player updates (the unhappy paths)
///////////////////////////////////////////////////////////

static void prv_assert_initial_playback_state(void) {
  pbl_test_assert_eq(music_get_playback_state(), MusicPlayStateUnknown);

  uint32_t track_pos_ms;
  uint32_t track_duration_ms;
  music_get_pos(&track_pos_ms, &track_duration_ms);
  pbl_test_assert_eq(track_pos_ms, 0);
  pbl_test_assert_eq(track_duration_ms, 0);

  pbl_test_assert_eq(music_get_playback_rate_percent(), 0);
}

PBL_TEST(ams, receive_non_numeric_player_playback_info_update) {
  prv_connect_ams();

  // Receive: 'A', 'B.0' playback rate, elapsed time 184.755s
  // 0000  00 01 00 41 2c 42 2e 30  2c 31 38 34 2e 37 35 35   ...A,B.0 ,184.755
  uint8_t nan_playback_info_update[] = {
    0x00, 0x01, 0x00, 0x41, 0x2c, 0x42, 0x2e, 0x30, 0x2c, 0x31, 0x38, 0x34, 0x2e, 0x37, 0x35, 0x35,
  };
  prv_receive_entity_update(nan_playback_info_update, sizeof(nan_playback_info_update));

  prv_assert_initial_playback_state();
}

PBL_TEST(ams, receive_incomplete_csv_list_player_playback_info_update) {
  prv_connect_ams();

  // Receive: playing, 200% playback rate
  // 0000  00 01 00 31 2c 32 2e 30    ...1,2.0
  uint8_t incomplete_playback_info_update[] = {
    0x00, 0x01, 0x00, 0x31, 0x2c, 0x32, 0x2e, 0x30,
  };
  prv_receive_entity_update(incomplete_playback_info_update,
                            sizeof(incomplete_playback_info_update));

  prv_assert_initial_playback_state();
}

PBL_TEST(ams, receive_trailing_comma_player_playback_info_update) {
  prv_connect_ams();

  // Receive: paused, 100% playback rate, elapsed time 2.0s, trailing comma
  // adding an empty 4th field.
  // 0000  00 01 00 30 2c 31 2c 32  2e 30 2c   ...0,1,2 .0,
  uint8_t trailing_comma_playback_info_update[] = {
    0x00, 0x01, 0x00, 0x30, 0x2c, 0x31, 0x2c, 0x32, 0x2e, 0x30, 0x2c,
  };
  prv_receive_entity_update(trailing_comma_playback_info_update,
                            sizeof(trailing_comma_playback_info_update));

  prv_assert_initial_playback_state();
}

PBL_TEST(ams, receive_comma_decimal_player_playback_info_update) {
  prv_connect_ams();

  // Receive: paused, "1,00" rate, "-0,00" elapsed time — floats formatted with
  // a comma decimal separator, as sent by some non-Apple AMS servers.
  // 0000  00 01 00 30 2c 31 2c 30  30 2c 2d 30 2c 30 30   ...0,1,0 0,-0,00
  uint8_t comma_decimal_playback_info_update[] = {
    0x00, 0x01, 0x00, 0x30, 0x2c, 0x31, 0x2c, 0x30, 0x30, 0x2c, 0x2d, 0x30, 0x2c, 0x30, 0x30,
  };
  prv_receive_entity_update(comma_decimal_playback_info_update,
                            sizeof(comma_decimal_playback_info_update));

  prv_assert_initial_playback_state();
}

PBL_TEST(ams, receive_malformed_player_volume_update) {
  prv_connect_ams();

  pbl_test_assert_eq(music_get_volume_percent(), 0);

  // Receive volume of 0.604925
  // 00 02 00 30 2e 41 30 34  39 32 35                  ...0.A04 925
  uint8_t volume_update[] = {
    0x00, 0x02, 0x00, 0x30, 0x2e, 0x41, 0x30, 0x34, 0x39, 0x32, 0x35,
  };
  prv_receive_entity_update(volume_update, sizeof(volume_update));

  pbl_test_assert_eq(music_get_volume_percent(), 0);
}

// Tests: Receiving Track updates
///////////////////////////////////////////////////////////

PBL_TEST(ams, receive_track_artist_update) {
  prv_connect_ams();

  // 0000  02 00 00 4d 69 6c 65 73  20 44 61 76 69 73         ...Miles  Davis
  uint8_t track_artist_update[] = {
    0x02, 0x00, 0x00, 0x4d, 0x69, 0x6c, 0x65, 0x73, 0x20, 0x44, 0x61, 0x76, 0x69, 0x73,
  };
  prv_receive_entity_update(track_artist_update, sizeof(track_artist_update));

  char artist[MUSIC_BUFFER_LENGTH];
  music_get_now_playing(nullptr, artist, nullptr);

  pbl_test_assert_str_eq(artist, "Miles Davis");
}

PBL_TEST(ams, receive_track_title_update) {
  prv_connect_ams();

  // 0000  02 02 00 53 6f 20 57 68  61 74                     ...So Wh at
  uint8_t track_title_update[] = {
    0x02, 0x02, 0x00, 0x53, 0x6f, 0x20, 0x57, 0x68, 0x61, 0x74,
  };
  prv_receive_entity_update(track_title_update, sizeof(track_title_update));

  char title[MUSIC_BUFFER_LENGTH];
  music_get_now_playing(title, nullptr, nullptr);

  pbl_test_assert_str_eq(title, "So What");
}

PBL_TEST(ams, receive_track_album_update) {
  prv_connect_ams();

  // 0000  02 01 00 4b 69 6e 64 20  4f 66 20 42 6c 75 65 20   ...Kind  Of Blue
  // 0010  28 4c 65 67 61 63 79 20  45 64 69 74 69 6f 6e 29   (Legacy  Edition)
  uint8_t track_album_update[] = {
    0x02, 0x01, 0x00, 0x4b, 0x69, 0x6e, 0x64, 0x20, 0x4f, 0x66, 0x20, 0x42, 0x6c, 0x75, 0x65, 0x20,
    0x28, 0x4c, 0x65, 0x67, 0x61, 0x63, 0x79, 0x20, 0x45, 0x64, 0x69, 0x74, 0x69, 0x6f, 0x6e, 0x29,
  };
  prv_receive_entity_update(track_album_update, sizeof(track_album_update));

  char album[MUSIC_BUFFER_LENGTH];
  music_get_now_playing(nullptr, nullptr, album);

  pbl_test_assert_str_eq(album, "Kind Of Blue (Legacy Edition)");
}

// Tests: Music service capabilities
///////////////////////////////////////////////////////////

PBL_TEST(ams, supported_capabilities) {
  prv_connect_ams();

  // music_is_progress_reporting_supported() relies on a valid track duration
  uint8_t track_duration_update[] = {
    0x02, 0x03, 0x00, 0x33, 0x31, 0x39, 0x2e, 0x35, 0x30, 0x37,
  };
  prv_receive_entity_update(track_duration_update, sizeof(track_duration_update));

  pbl_test_assert(music_is_playback_state_reporting_supported());
  pbl_test_assert(music_is_progress_reporting_supported());
  pbl_test_assert(music_is_volume_reporting_supported());
  pbl_test_assert(music_needs_user_to_start_playback_on_phone());
  for (MusicCommand cmd = 0; cmd < NumMusicCommand; ++cmd) {
    pbl_test_assert(music_is_command_supported(cmd));
  }

  pbl_test_assert(!music_is_command_supported(NumMusicCommand));
}

// Tests: Create & Destroy
///////////////////////////////////////////////////////////

PBL_TEST(ams, create_again_trips_assert) {
  pbl_test_assert_panic(ams_create(CONN_HANDLE));
}

PBL_TEST(ams, create_works_again_after_destroy) {
  ams_destroy();
  ams_create(CONN_HANDLE);
  // No assert hit.
}

PBL_TEST(ams, destroy_after_destroy_is_fine) {
  ams_destroy();
  ams_destroy();
  // No assert hit.
}

PBL_TEST(ams, destroy_disconnects_from_music_service) {
  prv_discover_ams();

  // Simulate successful subscription:
  prv_subscribed(0);

  ams_destroy();
  pbl_test_assert_str_eq(music_get_connected_server_debug_name(), nullptr);
}

// Test setup
///////////////////////////////////////////////////////////

PBL_TEST_SETUP(ams) {
  s_num_deferred_calls = 0;
  s_defer_launcher_task_callbacks = false;
  s_num_writes = 0;
  s_write_rc = 0;
  memset(&s_last_request, 0, sizeof(s_last_request));
  fake_rtc_init(1234, 5678);
  fake_event_init();
  fake_gattc_service_init();
  fake_gattc_service_set_write_handler(prv_handle_write);
  stub_pebble_tasks_set_current(PebbleTask_Main);
  ams_create(CONN_HANDLE);
  pbl_test_assert_str_eq(music_get_connected_server_debug_name(), nullptr);
}

PBL_TEST_TEARDOWN(ams) {
  ams_destroy();
}
