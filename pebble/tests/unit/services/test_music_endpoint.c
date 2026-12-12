/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/malloc.h>
#include <pbl/pp/protocol.h>
#include <pbl/pp/session.h>
#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/core/events.h>
#include <pebble/services/music.h>
#include <pebble/services/music_endpoint.h>
#include <pebble/services/music_endpoint_types.h>
#include <pebble/services/music_internal.h>
#include <stubs_imaging.h>

// Stubs & Fakes
///////////////////////////////////////////////////////////

#include <fake_events.h>
#include <fake_rtc.h>
#include <fake_session.h>
#include <fake_sys_work.h>
#include <pebble/core/event_loop.h>
#include <pebble/observers/observers.h>

void ams_music_disconnect(void) {
}

extern void music_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *msg,
                                        size_t length);

// Helpers
///////////////////////////////////////////////////////////

// Music notifications, posted through Main
///////////////////////////////////////////////////////////

#define MAX_PENDING_POSTS 8

static struct {
  CallbackEventCallback fn;
  void *data;
} s_pending_posts[MAX_PENDING_POSTS];
static int s_num_pending_posts;
static uint32_t s_post_count;
static void *s_last_datum;
static bool s_has_last;
static bool s_take_posts;

void main_work_call(CallbackEventCallback fn, void *data) {
  s_post_count++;
  s_last_datum = data;
  s_has_last = true;
  if (s_take_posts) {
    fn(data);
    return;
  }
  pbl_test_assert(s_num_pending_posts < MAX_PENDING_POSTS);
  s_pending_posts[s_num_pending_posts].fn = fn;
  s_pending_posts[s_num_pending_posts].data = data;
  s_num_pending_posts++;
}

//! Lets Main take the oldest post
static void prv_take_post(void) {
  pbl_test_assert(s_num_pending_posts > 0);
  const CallbackEventCallback fn = s_pending_posts[0].fn;
  void *data = s_pending_posts[0].data;
  s_num_pending_posts--;
  memmove(&s_pending_posts[0], &s_pending_posts[1],
          s_num_pending_posts * sizeof(s_pending_posts[0]));
  fn(data);
}

static void prv_receive_app_info_event_for_os(enum pbl_pp_remote_os os) {
  music_endpoint_handle_mobile_app_info_event(os);
}

static void prv_receive_app_info_event(bool is_android) {
  prv_receive_app_info_event_for_os(is_android ? PBL_PP_REMOTE_OS_ANDROID : PBL_PP_REMOTE_OS_IOS);
}

static void prv_receive_app_event(bool is_open) {
  const PebbleCommSessionEvent app_event =
      (const PebbleCommSessionEvent){.is_open = is_open, .is_system = true};
  music_endpoint_handle_mobile_app_event(&app_event);
}

static void prv_receive_pp_data(const uint8_t *data, uint16_t length) {
  s_has_last = false;
  music_protocol_msg_callback(nullptr, data, length);
}

static void prv_receive_and_assert_now_playing(bool expect_is_handled) {
  uint8_t msg[] = {0x10, 3,   'o', 'n',  'e',  3,    't',  'w',  'o',  5,    't', 'h',
                   'r',  'e', 'e', 0xAA, 0x00, 0x00, 0x00, 0xAA, 0x00, 0xAA, 0x00};
  prv_receive_pp_data(msg, sizeof(msg));

  if (expect_is_handled) {
    pbl_test_assert(s_has_last);
    pbl_test_assert_eq(music_event_type(s_last_datum), PebbleMediaEventTypeTrackPosChanged);

    char artist[MUSIC_BUFFER_LENGTH];
    char album[MUSIC_BUFFER_LENGTH];
    char title[MUSIC_BUFFER_LENGTH];

    music_get_now_playing(title, artist, album);

    pbl_test_assert_str_eq(artist, "one");
    pbl_test_assert_str_eq(album, "two");
    pbl_test_assert_str_eq(title, "three");

    uint32_t track_position, track_duration;
    music_get_pos(&track_position, &track_duration);
    pbl_test_assert_eq(track_duration, 0xAA);
  } else {
    pbl_test_assert(!s_has_last);
  }
}

static void prv_receive_and_assert_play_state(bool expect_is_handled) {
  uint8_t msg[] = {0x11, 0x01, 0xAA, 0x00, 0x00, 0x00, 0xAA, 0x00, 0x00, 0x00, 0x01, 0x01};
  prv_receive_pp_data(msg, sizeof(msg));

  if (expect_is_handled) {
    pbl_test_assert(s_has_last);
    pbl_test_assert_eq(music_event_type(s_last_datum), PebbleMediaEventTypeTrackPosChanged);

    pbl_test_assert_eq(music_get_playback_state(), 0x01);
    uint32_t track_position, track_duration;
    music_get_pos(&track_position, &track_duration);
    pbl_test_assert_eq(track_position, 0xAA);
    pbl_test_assert_eq(music_get_playback_rate_percent(), 0xAA);

  } else {
    pbl_test_assert(!s_has_last);
  }
}

static void prv_receive_and_assert_volume_info(bool expect_is_handled) {
  uint8_t msg[] = {0x12, 0x33};
  prv_receive_pp_data(msg, sizeof(msg));

  if (expect_is_handled) {
    pbl_test_assert(s_has_last);
    pbl_test_assert_eq(music_event_type(s_last_datum), PebbleMediaEventTypeVolumeChanged);

    pbl_test_assert_eq(music_get_volume_percent(), 0x33);

  } else {
    pbl_test_assert(!s_has_last);
  }
}

static void prv_receive_and_assert_player_info(bool expect_is_handled) {
  uint8_t msg[] = {0x13, 17,  'c', 'o', 'm', '.', 's', 'p', 'o', 't', 'i', 'f', 'y', '.',
                   'm',  'u', 's', 'i', 'c', 7,   'S', 'p', 'o', 't', 'i', 'f', 'y'};
  prv_receive_pp_data(msg, sizeof(msg));

  if (expect_is_handled) {
    pbl_test_assert(s_has_last);
    pbl_test_assert_eq(music_event_type(s_last_datum), PebbleMediaEventTypeNowPlayingChanged);

    char player_name[MUSIC_BUFFER_LENGTH];
    music_get_player_name(player_name);
    pbl_test_assert_str_eq(player_name, "Spotify");

  } else {
    pbl_test_assert(!s_has_last);
  }
}

static void prv_receive_and_assert_all(bool expect_is_handled) {
  prv_receive_and_assert_now_playing(expect_is_handled);
  prv_receive_and_assert_play_state(expect_is_handled);
  prv_receive_and_assert_volume_info(expect_is_handled);
  prv_receive_and_assert_player_info(expect_is_handled);
}

static const MusicServerImplementation s_dummy_server_implementation = {};
static void prv_set_dummy_server_connected(bool connected) {
  music_set_connected_server(&s_dummy_server_implementation, connected /* connected */);
}

static GBitmap *prv_make_album_art(void) {
  return pbl_zalloc(sizeof(GBitmap));
}

static void prv_assert_no_data_sent_cb(uint16_t endpoint_id, const uint8_t *data,
                                       unsigned int data_length) {
  pbl_test_assert(false);
}

static bool s_now_playing_requested;
static void prv_assert_now_playing_requested_cb(uint16_t endpoint_id, const uint8_t *data,
                                                unsigned int data_length) {
  pbl_test_assert_eq(data_length, 1);
  pbl_test_assert_eq(data[0], 0x08); // MusicEndpointCmdIDGetAllInfo
  s_now_playing_requested = true;
}

static bool s_next_track_command_sent;
static void prv_assert_next_track_command_sent_cb(uint16_t endpoint_id, const uint8_t *data,
                                                  unsigned int data_length) {
  pbl_test_assert_eq(data_length, 1);
  pbl_test_assert_eq(data[0], 0x04); // MusicEndpointCmdIDNextTrack
  s_next_track_command_sent = true;
}

static bool s_is_playback_cmd_sent;
static uint8_t s_playback_cmd_sent;
static void prv_assert_playback_command_sent_cb(uint16_t endpoint_id, const uint8_t *data,
                                                unsigned int data_length) {
  pbl_test_assert_eq(data_length, 1);
  if (!s_is_playback_cmd_sent) {
    s_playback_cmd_sent = data[0];
    s_is_playback_cmd_sent = true;
  } else {
    // Playback command is always followed by:
    pbl_test_assert_eq(data[0], 0x08); // MusicEndpointCmdIDGetAllInfo
  }
}

// Tests
///////////////////////////////////////////////////////////

struct fake_transport *s_transport;

PBL_TEST_SETUP(music_endpoint) {
  s_now_playing_requested = false;
  s_next_track_command_sent = false;
  s_is_playback_cmd_sent = false;
  s_playback_cmd_sent = ~0;
  fake_event_init();
  s_num_pending_posts = 0;
  s_post_count = 0;
  s_last_datum = nullptr;
  s_has_last = false;
  s_take_posts = true;
  fake_rtc_init(0, 0);
  fake_comm_session_init();
  music_init();
  music_album_art_retain();

  s_transport = fake_transport_create(PBL_PP_DESTINATION_SYSTEM, nullptr);
  fake_transport_set_connected(s_transport, true /* connected */);

  // Simulate connecting Pebble mobile app:
  prv_receive_app_event(true /* is_open */);
}

PBL_TEST_TEARDOWN(music_endpoint) {
  music_album_art_release();
  fake_comm_session_process_send_next();

  // Simulate disconnecting Pebble mobile app:
  prv_receive_app_event(false /* is_open */);

  fake_comm_session_cleanup();
}

PBL_TEST(music_endpoint, coalesce_untaken_events) {
  s_take_posts = false;
  s_post_count = 0;

  music_update_now_playing("one", 3, "artist", 6, "album", 5);
  music_update_track_position(1000);
  pbl_test_assert_eq(s_post_count, 2);

  music_update_now_playing("two", 3, "artist", 6, "album", 5);
  music_update_track_title("three", 5);
  music_update_track_position(2000);
  music_update_track_duration(5000);
  pbl_test_assert_eq(s_post_count, 2);

  char title[MUSIC_BUFFER_LENGTH];
  music_get_now_playing(title, nullptr, nullptr);
  pbl_test_assert_str_eq(title, "three");
  uint32_t track_position, track_duration;
  music_get_pos(&track_position, &track_duration);
  pbl_test_assert_eq(track_position, 2000);
  pbl_test_assert_eq(track_duration, 5000);

  music_update_player_volume_percent(10);
  music_update_player_volume_percent(20);
  pbl_test_assert_eq(s_post_count, 4);
}

PBL_TEST(music_endpoint, post_again_once_taken) {
  s_take_posts = false;
  s_post_count = 0;

  music_update_now_playing("one", 3, "artist", 6, "album", 5);
  music_update_track_position(1000);
  pbl_test_assert_eq(s_post_count, 2);

  prv_take_post(); // now playing
  music_update_now_playing("two", 3, "artist", 6, "album", 5);
  music_update_track_position(2000);
  pbl_test_assert_eq(s_post_count, 3);
  pbl_test_assert_eq(music_event_type(s_last_datum), PebbleMediaEventTypeNowPlayingChanged);

  prv_take_post(); // track position
  music_update_track_position(3000);
  pbl_test_assert_eq(s_post_count, 4);
  pbl_test_assert_eq(music_event_type(s_last_datum), PebbleMediaEventTypeTrackPosChanged);
}

PBL_TEST(music_endpoint, album_art_transfer_failure_does_not_latch) {
  music_update_now_playing("one", 3, "artist", 6, "album", 5);
  const uint8_t first_generation = music_get_now_playing_generation();
  music_set_album_art(nullptr, first_generation);
  pbl_test_assert(music_album_art_is_current());

  music_update_now_playing("two", 3, "artist", 6, "album", 5);
  const uint8_t failed_generation = music_get_now_playing_generation();
  s_has_last = false;
  music_album_art_transfer_failed(failed_generation);

  pbl_test_assert(!music_album_art_is_current());
  pbl_test_assert(s_has_last);
  pbl_test_assert_eq(music_event_type(s_last_datum), PebbleMediaEventTypeAlbumArtUpdated);
}

PBL_TEST(music_endpoint, no_art_response_latches_generation) {
  music_update_now_playing("no art", 6, "artist", 6, "album", 5);
  const uint8_t generation = music_get_now_playing_generation();
  s_has_last = false;
  music_set_album_art(nullptr, generation);

  pbl_test_assert(music_album_art_is_current());
  pbl_test_assert_eq(music_event_type(s_last_datum), PebbleMediaEventTypeAlbumArtUpdated);
}

PBL_TEST(music_endpoint, per_field_track_change_bumps_generation) {
  music_update_now_playing("one", 3, "artist", 6, "album", 5);
  music_set_album_art(nullptr, music_get_now_playing_generation());
  const uint8_t generation = music_get_now_playing_generation();

  music_update_track_title("one", 3);
  pbl_test_assert_eq(music_get_now_playing_generation(), generation);
  pbl_test_assert(music_album_art_is_current());

  music_update_track_title("two", 3);
  pbl_test_assert(music_get_now_playing_generation() != generation);
  pbl_test_assert(!music_album_art_is_current());
}

PBL_TEST(music_endpoint, held_art_is_released_when_transfer_starts) {
  music_update_now_playing("first", 5, "artist", 6, "album", 5);
  music_set_album_art(prv_make_album_art(), music_get_now_playing_generation());
  music_update_now_playing("second", 6, "artist", 6, "album", 5);
  const uint8_t generation = music_get_now_playing_generation();

  music_update_now_playing("second", 6, "artist", 6, "album", 5);
  pbl_test_assert(music_album_art_lock() != nullptr);
  music_album_art_unlock();

  pbl_test_assert(s_imaging_will_receive_handlers[ImagingImageTypeAlbumArt] != nullptr);
  s_imaging_will_receive_handlers[ImagingImageTypeAlbumArt](generation);
  pbl_test_assert(music_album_art_lock() == nullptr);
  music_album_art_unlock();
}

static GBitmap *prv_play_with_art(const char *title) {
  GBitmap *art = prv_make_album_art();

  music_update_now_playing(title, strlen(title), "artist", 6, "album", 5);
  music_set_album_art(art, music_get_now_playing_generation());
  return art;
}

PBL_TEST(music_endpoint, recent_art_needs_no_transfer) {
  const GBitmap *first = prv_play_with_art("first");
  prv_play_with_art("second");

  s_has_last = false;
  music_update_now_playing("first", 5, "artist", 6, "album", 5);

  pbl_test_assert(music_album_art_is_current());
  pbl_test_assert(music_album_art_lock() == first);
  music_album_art_unlock();
  pbl_test_assert_eq(music_event_type(s_last_datum), PebbleMediaEventTypeAlbumArtUpdated);
}

PBL_TEST(music_endpoint, oldest_recent_art_is_dropped) {
  prv_play_with_art("first");
  const GBitmap *second = prv_play_with_art("second");
  prv_play_with_art("third");
  prv_play_with_art("fourth");

  music_update_now_playing("first", 5, "artist", 6, "album", 5);
  pbl_test_assert(!music_album_art_is_current());

  music_update_now_playing("second", 6, "artist", 6, "album", 5);
  pbl_test_assert(music_album_art_is_current());
  pbl_test_assert(music_album_art_lock() == second);
  music_album_art_unlock();
}

PBL_TEST(music_endpoint, art_is_only_kept_while_in_use) {
  prv_play_with_art("first");
  prv_play_with_art("second");

  music_album_art_release();
  pbl_test_assert(!music_album_art_is_current());
  pbl_test_assert(music_album_art_lock() == nullptr);
  music_album_art_unlock();

  // Neither is art that arrives late
  music_set_album_art(prv_make_album_art(), music_get_now_playing_generation());
  pbl_test_assert(music_album_art_lock() == nullptr);
  music_album_art_unlock();

  music_update_now_playing("first", 5, "artist", 6, "album", 5);
  pbl_test_assert(!music_album_art_is_current());
}

PBL_TEST(music_endpoint, ignore_now_playing_while_not_connected) {
  // Don't connect app, but receive Now Playing info. Should be ignored:
  prv_receive_and_assert_all(false /* expect_is_handled */);
}

PBL_TEST(music_endpoint, ignore_now_playing_while_other_server_connected) {
  // Another music server connects:
  prv_set_dummy_server_connected(true /* connected */);

  // Android app connects:
  prv_receive_app_info_event(true /* is_android */);

  // Receive Now Playing info. Should be ignored, because other server is connected:
  prv_receive_and_assert_all(false /* expect_is_handled*/);

  // Disconnect dummy server, to clean up after ourselves:
  prv_set_dummy_server_connected(false /* connected */);
}

PBL_TEST(music_endpoint, ignore_now_playing_from_ios_app) {
  // iOS app connects:
  prv_receive_app_info_event(false /* is_android */);
  // iOS app is not supposed to use this endpoint:
  prv_receive_and_assert_all(false /* expect_is_handled*/);
}

PBL_TEST(music_endpoint, request_now_playing_from_desktop_app) {
  fake_transport_set_sent_cb(s_transport, &prv_assert_now_playing_requested_cb);

  // A desktop app has no Apple Media Service to read instead:
  prv_receive_app_info_event_for_os(PBL_PP_REMOTE_OS_OSX);

  fake_comm_session_process_send_next();
  pbl_test_assert(s_now_playing_requested);
}

PBL_TEST(music_endpoint, ignore_now_playing_from_app_of_unknown_os) {
  // An app that does not say what it runs on could be an iOS one:
  prv_receive_app_info_event_for_os(PBL_PP_REMOTE_OS_UNKNOWN);
  prv_receive_and_assert_all(false /* expect_is_handled*/);
}

PBL_TEST(music_endpoint, request_now_playing_upon_connect) {
  fake_transport_set_sent_cb(s_transport, &prv_assert_now_playing_requested_cb);

  // Android app connects:
  prv_receive_app_info_event(true /* is_android */);

  fake_comm_session_process_send_next();
  pbl_test_assert(s_now_playing_requested);
}

PBL_TEST(music_endpoint, receive_now_playing_while_connected) {
  // Android app connects:
  prv_receive_app_info_event(true /* is_android */);
  prv_receive_and_assert_all(true /* expect_is_handled*/);
}

PBL_TEST(music_endpoint, ignore_unknown_message) {
  // Android app connects:
  prv_receive_app_info_event(true /* is_android */);
  uint8_t unknown_msg[] = {0xff};
  prv_receive_pp_data(unknown_msg, sizeof(unknown_msg));
  pbl_test_assert(!s_has_last);
}

PBL_TEST(music_endpoint, receive_zero_length_now_playing) {
  // Android app connects:
  prv_receive_app_info_event(true /* is_android */);
  prv_receive_and_assert_all(true /* expect_is_handled*/);
  pbl_test_assert(music_has_now_playing());

  uint8_t zero_length_now_playing[] = {0x10, 0, 0, 0};
  prv_receive_pp_data(zero_length_now_playing, sizeof(zero_length_now_playing));
  pbl_test_assert(!music_has_now_playing());
}

PBL_TEST(music_endpoint, ignore_malformatted_messages) {
  // Android app connects:
  prv_receive_app_info_event(true /* is_android */);
  const uint8_t malformatted_artist[] = {0x10, 14, 'o', 'n', 'e', 3,   't', 'w',
                                         'o',  5,  't', 'h', 'r', 'e', 'e'};
  const uint8_t malformatted_album[] = {0x10, 3, 'o', 'n', 'e', 10,  't', 'w',
                                        'o',  5, 't', 'h', 'r', 'e', 'e'};
  const uint8_t malformatted_title[] = {0x10, 3, 'o', 'n', 'e', 3,   't', 'w',
                                        'o',  6, 't', 'h', 'r', 'e', 'e'};
  const uint8_t malformatted_player[] = {0x13, 17,  'c', 'o', 'm', '.', 's', 'p', 'o',
                                         't',  'i', 'f', 'y', '.', 'm', 'u', 's', 'i',
                                         'c',  9,   'S', 'p', 'o', 't', 'i', 'f', 'y'};
  struct {
    const uint8_t *data;
    uint16_t length;
  } test_vectors[] = {
    {malformatted_artist, sizeof(malformatted_artist)},
    {malformatted_album, sizeof(malformatted_album)},
    {malformatted_title, sizeof(malformatted_title)},
    {malformatted_player, sizeof(malformatted_player)}
  };
  for (int i = 0; i < PBL_ARRAY_SIZE(test_vectors); ++i) {
    prv_receive_pp_data(test_vectors[i].data, test_vectors[i].length);
    pbl_test_assert(!s_has_last);
  }
}

PBL_TEST(music_endpoint, supported_capabilities) {
  // Android app connects:
  prv_receive_app_info_event(true /* is_android */);
  // music_is_progress_reporting_supported() relies on a valid track duration
  prv_receive_and_assert_all(true /* expect_is_handled*/);

  pbl_test_assert(music_is_playback_state_reporting_supported());
  pbl_test_assert(music_is_progress_reporting_supported());
  pbl_test_assert(music_is_volume_reporting_supported());
  pbl_test_assert(!music_needs_user_to_start_playback_on_phone());
  for (MusicCommand cmd = 0; cmd < NumMusicCommand; ++cmd) {
    bool expect_supported = true;
    if (cmd == MusicCommandAdvanceRepeatMode || cmd == MusicCommandAdvanceShuffleMode ||
        cmd == MusicCommandSkipForward || cmd == MusicCommandSkipBackward ||
        cmd == MusicCommandLike || cmd == MusicCommandDislike || cmd == MusicCommandBookmark) {
      expect_supported = false;
    }
    pbl_test_assert_eq((bool)(music_is_command_supported(cmd)), (bool)(expect_supported));
  }
}

PBL_TEST(music_endpoint, skip_seeks_within_track) {
  prv_receive_app_info_event(true /* is_android */);

  // Phone apps that predate the flag send the shorter message.
  uint8_t no_flags[] = {0x11, 0x01, 0xAA, 0x00, 0x00, 0x00, 0xAA, 0x00, 0x00, 0x00, 0x01, 0x01};
  prv_receive_pp_data(no_flags, sizeof(no_flags));
  pbl_test_assert(!music_skip_seeks_within_track());

  uint8_t seeks[] = {
    0x11,
    0x01,
    0xAA,
    0x00,
    0x00,
    0x00,
    0xAA,
    0x00,
    0x00,
    0x00,
    0x01,
    0x01,
    MusicEndpointSkipSeeksWithinTrack
  };
  prv_receive_pp_data(seeks, sizeof(seeks));
  pbl_test_assert(music_skip_seeks_within_track());

  // Back to a player that changes track.
  prv_receive_pp_data(no_flags, sizeof(no_flags));
  pbl_test_assert(!music_skip_seeks_within_track());
}

PBL_TEST(music_endpoint, low_latency_for_period) {
  // Android app connects:
  prv_receive_app_info_event(true /* is_android */);

  pbl_test_assert_eq(fake_comm_session_get_responsiveness_max_period(), 0);
  music_request_low_latency_for_period(2000);
  pbl_test_assert_eq(fake_comm_session_get_responsiveness_max_period(), 2);
}

PBL_TEST(music_endpoint, send_unsupported_command) {
  // Android app connects:
  prv_receive_app_info_event(true /* is_android */);
  fake_comm_session_process_send_next(); // send out any pending data

  // Attempting to send an unsupported command should not result in any data getting sent out:
  fake_transport_set_sent_cb(s_transport, prv_assert_no_data_sent_cb);
  music_command_send(MusicCommandAdvanceRepeatMode);
  fake_comm_session_process_send_next();
}

PBL_TEST(music_endpoint, send_next_track_command) {
  // Android app connects:
  prv_receive_app_info_event(true /* is_android */);
  fake_comm_session_process_send_next(); // send out any pending data

  fake_transport_set_sent_cb(s_transport, prv_assert_next_track_command_sent_cb);
  music_command_send(MusicCommandNextTrack);
  fake_comm_session_process_send_next();

  pbl_test_assert(s_next_track_command_sent);
}

PBL_TEST(music_endpoint, send_playback_command) {
  // Android app connects:
  prv_receive_app_info_event(true /* is_android */);
  fake_comm_session_process_send_next(); // send out any pending data

  MusicCommand cmds[] = {
    MusicCommandTogglePlayPause,
    MusicCommandPause,
    MusicCommandPlay,
  };

  uint8_t opcodes[] = {
    0x1,
    0x2,
    0x3,
  };

  fake_transport_set_sent_cb(s_transport, prv_assert_playback_command_sent_cb);
  for (int i = 0; i < PBL_ARRAY_SIZE(cmds); ++i) {
    music_command_send(cmds[i]);
    fake_comm_session_process_send_next();
    pbl_test_assert_eq(s_is_playback_cmd_sent, true);
    pbl_test_assert_eq(s_playback_cmd_sent, opcodes[i]);
    s_is_playback_cmd_sent = false;
  }
}

PBL_TEST(music_endpoint, player_name_not_available) {
  // Android app connects:
  prv_receive_app_info_event(true /* is_android */);

  pbl_test_assert(!music_get_player_name(nullptr));
}
