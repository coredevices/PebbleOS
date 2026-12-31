/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/applib/accel_service.h>
#include <pebble/applib/graphics/context.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/tick_timer_service.h>
#include <pebble/applib/touch_service.h>
#include <pebble/applib/ui/action_bar_layer.h>
#include <pebble/graphics/animation/property_animation.h>
#include <pebble/graphics/animation/property_animation_private.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/graphics/ui/recognizer/list.h>
#include <pebble/graphics/ui/recognizer/manager.h>
#include <pebble/graphics/ui/recognizer/recognizer.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/services/imaging.h>
#include <pebble/services/music.h>
#include <pebble/services/vibes/vibe_score.h>
#include <pebble/shell/system_theme.h>

// Fakes
/////////////////////

#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <support/fixtures/load_test_resources.h>

// Stubs
/////////////////////

// Music service fake
/////////////////////

static char s_music_title[MUSIC_BUFFER_LENGTH];
static char s_music_artist[MUSIC_BUFFER_LENGTH];
static MusicPlayState s_music_play_state;
static uint32_t s_music_track_pos_ms;
static uint32_t s_music_track_length_ms;
static bool s_music_needs_user_to_start_playback;
static bool s_music_progress_supported;

void music_get_now_playing(char *title, char *artist, char *album) {
  if (title) {
    strcpy(title, s_music_title);
  }
  if (artist) {
    strcpy(artist, s_music_artist);
  }
  if (album) {
    album[0] = '\0';
  }
}

MusicPlayState music_get_playback_state(void) {
  return s_music_play_state;
}

void music_get_pos(uint32_t *track_pos_ms, uint32_t *track_length_ms) {
  *track_pos_ms = s_music_track_pos_ms;
  *track_length_ms = s_music_track_length_ms;
}

bool music_is_progress_reporting_supported(void) {
  return s_music_progress_supported;
}

bool music_needs_user_to_start_playback_on_phone(void) {
  return s_music_needs_user_to_start_playback;
}

static bool s_music_volume_supported;
static MusicCommand s_sent_commands[16];
static int s_sent_command_count;

bool music_is_command_supported(MusicCommand command) {
  if (command == MusicCommandVolumeUp || command == MusicCommandVolumeDown) {
    return s_music_volume_supported;
  }
  return true;
}

bool music_skip_seeks_within_track(void) {
  return false;
}

void music_command_send(MusicCommand command) {
  if (s_sent_command_count < (int)PBL_ARRAY_SIZE(s_sent_commands)) {
    s_sent_commands[s_sent_command_count++] = command;
  }
}

void music_request_low_latency_for_period(uint32_t period_ms) {
}

bool music_has_now_playing(void) {
  return s_music_title[0] != '\0' || s_music_artist[0] != '\0';
}

static uint8_t s_music_now_playing_generation;

uint8_t music_get_now_playing_generation(void) {
  return s_music_now_playing_generation;
}

// Album art fake: the tests hand the "service-owned" cover bitmap straight to the app.
static GBitmap *s_album_art;
static bool s_album_art_current;
static int s_album_art_lock_depth;

const struct GBitmap *music_album_art_lock(void) {
  s_album_art_lock_depth++;
  return s_album_art;
}

void music_album_art_unlock(void) {
  pbl_test_assert(s_album_art_lock_depth > 0);
  s_album_art_lock_depth--;
}

void music_album_art_retain(void) {
}

void music_album_art_release(void) {
}

bool music_album_art_is_current(void) {
  return s_album_art_current;
}

// Imaging service fake: records the album art requests the app makes.
static bool s_imaging_supported;
static int s_imaging_request_count;
static uint8_t s_imaging_request_token;
static ImagingFormat s_imaging_request_format;
static uint16_t s_imaging_request_width;
static uint16_t s_imaging_request_height;
static char s_imaging_request_title[MUSIC_BUFFER_LENGTH];
static char s_imaging_request_artist[MUSIC_BUFFER_LENGTH];

bool imaging_is_type_supported(ImagingImageType image_type) {
  return s_imaging_supported;
}

bool imaging_request_album_art(uint8_t token, ImagingFormat format, uint16_t width, uint16_t height,
                               const char *title, const char *artist) {
  if (!s_imaging_supported) {
    return false;
  }
  s_imaging_request_count++;
  s_imaging_request_token = token;
  s_imaging_request_format = format;
  s_imaging_request_width = width;
  s_imaging_request_height = height;
  strncpy(s_imaging_request_title, title, sizeof(s_imaging_request_title) - 1);
  strncpy(s_imaging_request_artist, artist, sizeof(s_imaging_request_artist) - 1);
  return true;
}

// Shell prefs fake
/////////////////////

static bool s_prefs_music_show_volume_controls;
static bool s_prefs_music_show_progress_bar;
static bool s_prefs_music_show_album_art;
static bool s_prefs_music_touch_volume_controls;
static bool s_touch_globally_enabled;
static bool s_touch_nav_menu_enabled;
static bool s_left_handed;

static TouchServiceHandler s_touch_handler;
static void *s_touch_context;
static int s_touch_subscribe_count;
static int s_touch_unsubscribe_count;

bool sys_display_orientation_is_left(void) {
  return s_left_handed;
}

bool shell_prefs_get_music_show_volume_controls(void) {
  return s_prefs_music_show_volume_controls;
}

bool shell_prefs_get_music_show_progress_bar(void) {
  return s_prefs_music_show_progress_bar;
}

bool shell_prefs_get_music_show_album_art(void) {
  return s_prefs_music_show_album_art;
}

bool shell_prefs_get_music_touch_volume_controls(void) {
  return s_prefs_music_touch_volume_controls;
}

bool touch_is_globally_enabled(void) {
  return s_touch_globally_enabled;
}

bool touch_navigation_menu_is_enabled(void) {
  return s_touch_nav_menu_enabled;
}

void touch_service_subscribe(TouchServiceHandler handler, void *context) {
  s_touch_handler = handler;
  s_touch_context = context;
  s_touch_subscribe_count++;
}

void touch_service_unsubscribe(void) {
  s_touch_handler = nullptr;
  s_touch_context = nullptr;
  s_touch_unsubscribe_count++;
}

void sys_touch_set_action_bar(const GRect *frame, uint8_t icon_mask) {
}

void recognizer_destroy(Recognizer *recognizer) {
}

void recognizer_add_to_list(Recognizer *recognizer, RecognizerList *list) {
}

void recognizer_remove_from_list(Recognizer *recognizer, RecognizerList *list) {
}

bool recognizer_list_iterate(RecognizerList *list, RecognizerListIteratorCb iter_cb,
                             void *context) {
  return false;
}

void recognizer_manager_cancel_and_reset(RecognizerManager *manager) {
}

void recognizer_manager_register_recognizer(RecognizerManager *manager, Recognizer *recognizer) {
}

void recognizer_manager_deregister_recognizer(RecognizerManager *manager, Recognizer *recognizer) {
}

void recognizer_manager_set_window(RecognizerManager *manager, Window *window) {
}

// Misc stubs
/////////////////////

void app_event_loop(void) {
}

void tick_timer_service_subscribe(TimeUnits tick_units, TickHandler handler) {
}

void tick_timer_service_unsubscribe(void) {
}

void accel_tap_service_subscribe(AccelTapHandler handler) {
}

void accel_tap_service_unsubscribe(void) {
}

VibeScore *vibe_score_create_with_resource(uint32_t resource_id) {
  return nullptr;
}

// Text slide animations created by the app, recorded so tests can check where the text moves.
typedef struct {
  const void *subject;
  GRect from;
  GRect to;
} AnimationRecord;

static AnimationRecord s_bounds_animations[16];
static int s_bounds_animation_count;
static AnimationRecord s_frame_animations[16];
static int s_frame_animation_count;

static void prv_record_animation(AnimationRecord *records, int *count, const void *subject,
                                 GRect from, GRect to) {
  if (*count < 16) {
    records[(*count)++] = (AnimationRecord){.subject = subject, .from = from, .to = to};
  }
}

PropertyAnimation *property_animation_create_bounds_origin(struct Layer *layer, GPoint *from,
                                                           GPoint *to) {
  prv_record_animation(s_bounds_animations, &s_bounds_animation_count, layer,
                       (GRect){.origin = *from}, (GRect){.origin = *to});
  return nullptr;
}

void property_animation_update_grect(PropertyAnimation *property_animation,
                                     const uint32_t distance_normalized) {
}

bool scroll_layer_is_instance(const Layer *layer) {
  return false;
}

uint16_t time_ms(time_t *tloc, uint16_t *out_ms) {
  return 0;
}

void clock_copy_time_string(char *buffer, uint8_t size) {
  strncpy(buffer, "12:00 PM", size);
}

// Mirror the real system theme font table for the default content size, so
// text renders exactly as it does on the target platform.
GFont system_theme_get_font_for_default_size(TextStyleFont font) {
  const bool large = (PreferredContentSizeDefault == PreferredContentSizeLarge);
  const char *key;
  switch (font) {
    case TextStyleFont_Header:
      key = large ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD;
      break;
    case TextStyleFont_Subtitle:
      key = large ? FONT_KEY_GOTHIC_28 : FONT_KEY_GOTHIC_24_BOLD;
      break;
    default:
      key = FONT_KEY_GOTHIC_18_BOLD;
      break;
  }
  return fonts_get_system_font(key);
}

// Helper Functions
/////////////////////

#include <graphics/util.h>

// App under test
/////////////////////

#include <apps/normal/system/music.c>

PropertyAnimation *property_animation_create(const PropertyAnimationImplementation *implementation,
                                             void *subject, void *from_value, void *to_value) {
  if (implementation == &s_frame_layer_implementation) {
    prv_record_animation(s_frame_animations, &s_frame_animation_count, subject,
                         *(GRect *)from_value, *(GRect *)to_value);
  }
  PropertyAnimationPrivate *animation = malloc(sizeof(PropertyAnimationPrivate));
  property_animation_init((PropertyAnimation *)animation, implementation, subject, from_value,
                          to_value);
  return (PropertyAnimation *)animation;
}

// Setup and Teardown
////////////////////////////////////

static GTextContext s_ctx;
static FrameBuffer s_fb;

GContext *graphics_context_get_current_context(void) {
  return &s_ctx.gcontext;
}

PBL_TEST_SETUP(music) {
  s_left_handed = false;
  s_music_title[0] = '\0';
  s_music_artist[0] = '\0';
  s_music_play_state = MusicPlayStateUnknown;
  s_music_track_pos_ms = 0;
  s_music_track_length_ms = 0;
  s_music_needs_user_to_start_playback = false;
  s_music_progress_supported = false;
  s_music_volume_supported = true;
  s_sent_command_count = 0;
  s_music_now_playing_generation = 0;

  s_album_art = nullptr;
  s_album_art_current = false;
  s_album_art_lock_depth = 0;

  s_imaging_supported = false;
  s_imaging_request_count = 0;

  s_bounds_animation_count = 0;
  s_frame_animation_count = 0;

  // Firmware defaults
  s_prefs_music_show_volume_controls = true;
  s_prefs_music_show_progress_bar = true;
  s_prefs_music_show_album_art = false;
  s_prefs_music_touch_volume_controls = false;
  s_touch_globally_enabled = true;
  s_touch_nav_menu_enabled = true;

  s_touch_handler = nullptr;
  s_touch_context = nullptr;
  s_touch_subscribe_count = 0;
  s_touch_unsubscribe_count = 0;

  framebuffer_init(&s_fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  framebuffer_clear(&s_fb);
  graphics_text_context_init(&s_ctx, &s_fb, GContextInitializationMode_App);
  s_app_state_get_graphics_context = &s_ctx.gcontext;

  fake_spi_flash_init(0 /* offset */, 0x1000000 /* length */);
  fake_pfs_mount();
  pbl_fs_format("/");
  load_resource_fixture_in_flash(RESOURCES_FIXTURE_PATH, SYSTEM_RESOURCES_FIXTURE_NAME,
                                 false /* is_next */);
  resource_init();
}

PBL_TEST_TEARDOWN(music) {
  // The app must never leave the service's art bitmap locked.
  pbl_test_assert_eq(s_album_art_lock_depth, 0);
  if (s_album_art) {
    free(s_album_art->addr);
    free(s_album_art->palette);
    free(s_album_art);
    s_album_art = nullptr;
  }
}

// Helpers
//////////////////////

static void prv_set_now_playing(const char *title, const char *artist) {
  strncpy(s_music_title, title, sizeof(s_music_title));
  s_music_title[sizeof(s_music_title) - 1] = '\0';
  strncpy(s_music_artist, artist, sizeof(s_music_artist));
  s_music_artist[sizeof(s_music_artist) - 1] = '\0';
}

static void prv_launch_app_and_render(void) {
  prv_handle_init();
  MusicAppData *data = app_state_get_user_data();
  Window *window = data->no_music_window ? &data->no_music_window->window : &data->window;
  window_set_on_screen(window, true, true);
  window_render(window, &s_ctx.gcontext);
}

#if MUSIC_ALBUM_ART_SUPPORTED
static void prv_render(void) {
  MusicAppData *data = app_state_get_user_data();
  window_render(&data->window, &s_ctx.gcontext);
}

// Hand the app the cover the imaging service would have delivered: art-square-sized (the size the
// app requests for this platform), 4-bit palette.
static void prv_receive_album_art(void) {
  s_album_art = get_gbitmap_from_pbi("test_music__art_cover_" PLATFORM_NAME ".pbi");
  pbl_test_assert(s_album_art != nullptr);
  s_album_art_current = true;
}
#endif

static const AnimationRecord *prv_find_animation(const AnimationRecord *records, int count,
                                                 const void *subject) {
  for (int i = count - 1; i >= 0; i--) {
    if (records[i].subject == subject) {
      return &records[i];
    }
  }
  pbl_test_fail("no animation recorded for the layer");
  return nullptr;
}

// The text must slide up out of the layer from where it rests and drop back into the same frame.
static void prv_check_slide(const Layer *layer, GRect frame, GPoint origin) {
  const AnimationRecord *up =
      prv_find_animation(s_bounds_animations, s_bounds_animation_count, layer);
  pbl_test_assert_eq(up->from.origin.x, origin.x);
  pbl_test_assert_eq(up->from.origin.y, origin.y);
  pbl_test_assert_eq(up->to.origin.y, origin.y - layer->bounds.size.h);

  const AnimationRecord *back =
      prv_find_animation(s_frame_animations, s_frame_animation_count, layer);
  pbl_test_assert(grect_equal(&back->to, &frame));
  pbl_test_assert_eq(back->from.origin.y, frame.origin.y - BOUNCEBACK_OFFSET);
}

// Change the track on the running app and step its title/artist slide through to the end.
static void prv_change_track_and_check_slide(void) {
  MusicAppData *data = app_state_get_user_data();
  Layer *title = &data->title_text_layer.layer;
  Layer *artist = &data->artist_text_layer.layer;
  const GRect title_frame = title->frame;
  const GPoint title_origin = title->bounds.origin;
  const GRect artist_frame = artist->frame;
  const GPoint artist_origin = artist->bounds.origin;
  const bool title_clips = layer_get_clips(title);
  const bool artist_clips = layer_get_clips(artist);
  s_bounds_animation_count = 0;
  s_frame_animation_count = 0;

  prv_set_now_playing("Track Two", "Artist Two");
  s_music_now_playing_generation++;
  prv_music_event_handler(music_event_datum(PebbleMediaEventTypeNowPlayingChanged, 0), nullptr);

  // The old text slides out first; the new text is swapped in mid-slide.
  pbl_test_assert(animation_is_scheduled(data->transition));
  pbl_test_assert_str_eq(data->title_buffer, "Track One");
  prv_check_slide(title, title_frame, title_origin);
  prv_check_slide(artist, artist_frame, artist_origin);

  prv_flip_animated_text(nullptr, true, data);
  pbl_test_assert_str_eq(data->title_buffer, "Track Two");
  pbl_test_assert_str_eq(data->artist_buffer, "Artist Two");
  pbl_test_assert(grect_equal(&title->frame, &title_frame));
  pbl_test_assert_eq(title->bounds.origin.y, title_origin.y);
  pbl_test_assert_eq(artist->bounds.origin.y, artist_origin.y);

  Animation *transition = data->transition;
  prv_transition_stopped(transition, true, data);
  animation_destroy(transition);
  pbl_test_assert_eq(layer_get_clips(title), title_clips);
  pbl_test_assert_eq(layer_get_clips(artist), artist_clips);
}

// Tests
//////////////////////
PBL_TEST(music, track_change_slides_text) {
  prv_set_now_playing("Track One", "Artist One");
  s_music_play_state = MusicPlayStatePlaying;
  prv_launch_app_and_render();
  prv_change_track_and_check_slide();
}

PBL_TEST(music, track_change_slides_text_over_album_art) {
#if MUSIC_ALBUM_ART_SUPPORTED
  prv_set_now_playing("Track One", "Artist One");
  s_music_play_state = MusicPlayStatePlaying;
  s_music_now_playing_generation = 1;
  s_imaging_supported = true;
  s_prefs_music_show_album_art = true;
  prv_receive_album_art();
  prv_launch_app_and_render();
  pbl_test_assert(((MusicAppData *)app_state_get_user_data())->has_album_art);
  prv_change_track_and_check_slide();
#endif
}

// Turning art off mid-slide must land on the stock layout, not the media frames the slide
// was heading back to.
PBL_TEST(music, album_art_toggled_off_mid_slide) {
#if PBL_RECT && MUSIC_ALBUM_ART_SUPPORTED
  prv_set_now_playing("Track One", "Artist One");
  s_music_play_state = MusicPlayStatePlaying;
  s_music_now_playing_generation = 1;
  s_imaging_supported = true;
  s_prefs_music_show_album_art = true;
  prv_receive_album_art();
  prv_launch_app_and_render();
  MusicAppData *data = app_state_get_user_data();

  prv_set_now_playing("Track Two", "Artist Two");
  s_music_now_playing_generation++;
  prv_music_event_handler(music_event_datum(PebbleMediaEventTypeNowPlayingChanged, 0), nullptr);
  pbl_test_assert(animation_is_scheduled(data->transition));

  s_prefs_music_show_album_art = false;
  prv_pref_change_handler(MUSIC_SHOW_ALBUM_ART_PREF_KEY, nullptr);
  pbl_test_assert(!animation_is_scheduled(data->transition));
  const GRect title_rect = prv_title_rect();
  pbl_test_assert(grect_equal(&data->title_text_layer.layer.frame, &title_rect));
  pbl_test_assert_eq(data->title_text_layer.layer.bounds.origin.y, -TITLE_BOUNDS_OFFSET);
#endif
}

PBL_TEST(music, playing) {
  prv_set_now_playing("Just Like Heaven", "The Cure");
  s_music_play_state = MusicPlayStatePlaying;
  s_music_track_pos_ms = 75 * 1000;
  s_music_track_length_ms = 245 * 1000;
  s_music_progress_supported = true;

  prv_launch_app_and_render();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(music, playing_long_text) {
  prv_set_now_playing("It Could Be The First Day Of Springtime", "Godspeed You! Black Emperor");
  s_music_play_state = MusicPlayStatePlaying;
  s_music_track_pos_ms = 754 * 1000;
  s_music_track_length_ms = 3945 * 1000;
  s_music_progress_supported = true;

  prv_launch_app_and_render();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(music, playing_emoji) {
  prv_set_now_playing("Heaven \xF0\x9F\x98\x80\xF0\x9F\x8E\xB8", "The Cure \xF0\x9F\x98\x8E");
  s_music_play_state = MusicPlayStatePlaying;
  s_music_track_pos_ms = 75 * 1000;
  s_music_track_length_ms = 245 * 1000;
  s_music_progress_supported = true;

  prv_launch_app_and_render();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(music, paused) {
  prv_set_now_playing("Just Like Heaven", "The Cure");
  s_music_play_state = MusicPlayStatePaused;
  s_music_track_pos_ms = 75 * 1000;
  s_music_track_length_ms = 245 * 1000;
  s_music_progress_supported = true;

  prv_launch_app_and_render();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(music, no_progress_reporting) {
  prv_set_now_playing("Just Like Heaven", "The Cure");
  s_music_play_state = MusicPlayStatePlaying;

  prv_launch_app_and_render();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(music, no_music) {
  s_music_needs_user_to_start_playback = true;

  prv_launch_app_and_render();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

// Album art
//////////////////////

// On launch with art enabled but none fetched yet, the app asks the imaging service for a cover
// sized to its art square, keyed to the current track. Platforms without art support never ask.
PBL_TEST(music, album_art_requested_on_launch) {
  prv_set_now_playing("Crumbling Castle", "King Gizzard & The Lizard Wizard");
  s_music_play_state = MusicPlayStatePlaying;
  s_music_now_playing_generation = 1;
  s_imaging_supported = true;
  s_prefs_music_show_album_art = true;

  prv_launch_app_and_render();

#if MUSIC_ALBUM_ART_SUPPORTED
  pbl_test_assert_eq(s_imaging_request_count, 1);
  pbl_test_assert_eq(s_imaging_request_token, 1);
  pbl_test_assert_eq(s_imaging_request_format, ImagingFormat4BitPalette);
  const int16_t side = PBL_IF_RECT_ELSE(PBL_DISPLAY_WIDTH - ACTION_BAR_WIDTH, PBL_DISPLAY_WIDTH);
  pbl_test_assert_eq(s_imaging_request_width, side);
  pbl_test_assert_eq(s_imaging_request_height, side);
  pbl_test_assert_str_eq(s_imaging_request_title, "Crumbling Castle");
  pbl_test_assert_str_eq(s_imaging_request_artist, "King Gizzard & The Lizard Wizard");
#else
  pbl_test_assert_eq(s_imaging_request_count, 0);
#endif
}

PBL_TEST(music, album_art_not_requested_when_pref_off) {
  prv_set_now_playing("Crumbling Castle", "King Gizzard & The Lizard Wizard");
  s_music_play_state = MusicPlayStatePlaying;
  s_music_now_playing_generation = 1;
  s_imaging_supported = true;
  s_prefs_music_show_album_art = false;

  prv_launch_app_and_render();
  pbl_test_assert_eq(s_imaging_request_count, 0);
}

PBL_TEST(music, album_art_failure_retries_are_bounded_per_generation) {
#if MUSIC_ALBUM_ART_SUPPORTED
  prv_set_now_playing("Track One", "Artist");
  s_music_now_playing_generation = 1;
  s_imaging_supported = true;
  s_prefs_music_show_album_art = true;
  prv_launch_app_and_render();
  pbl_test_assert_eq(s_imaging_request_count, 1);

  void *event = music_event_datum(PebbleMediaEventTypeAlbumArtUpdated, 0);
  prv_music_event_handler(event, nullptr);
  prv_album_art_retry_timer(app_state_get_user_data());
  pbl_test_assert_eq(s_imaging_request_count, 2);
  prv_music_event_handler(event, nullptr);
  prv_album_art_retry_timer(app_state_get_user_data());
  pbl_test_assert_eq(s_imaging_request_count, 3);
  prv_music_event_handler(event, nullptr);
  prv_album_art_retry_timer(app_state_get_user_data());
  pbl_test_assert_eq(s_imaging_request_count, 3);

  prv_set_now_playing("Track Two", "Artist");
  s_music_now_playing_generation = 2;
  event = music_event_datum(PebbleMediaEventTypeNowPlayingChanged, 0);
  prv_music_event_handler(event, nullptr);
  prv_album_art_request_timer(app_state_get_user_data());
  pbl_test_assert_eq(s_imaging_request_count, 4);

  s_album_art_current = true;
  event = music_event_datum(PebbleMediaEventTypeAlbumArtUpdated, 0);
  prv_music_event_handler(event, nullptr);
  prv_album_art_retry_timer(app_state_get_user_data());
  pbl_test_assert_eq(s_imaging_request_count, 4);
#endif
}

PBL_TEST(music, album_art_requests_coalesce_now_playing_updates) {
#if MUSIC_ALBUM_ART_SUPPORTED
  prv_set_now_playing("Track One", "Artist");
  s_music_now_playing_generation = 1;
  s_imaging_supported = true;
  s_prefs_music_show_album_art = true;
  prv_launch_app_and_render();
  pbl_test_assert_eq(s_imaging_request_count, 1);

  void *event = music_event_datum(PebbleMediaEventTypeNowPlayingChanged, 0);
  prv_set_now_playing("Track Two", "Artist");
  s_music_now_playing_generation = 2;
  prv_music_event_handler(event, nullptr);
  prv_set_now_playing("Track Two", "New Artist");
  s_music_now_playing_generation = 3;
  prv_music_event_handler(event, nullptr);
  pbl_test_assert_eq(s_imaging_request_count, 1);

  prv_album_art_request_timer(app_state_get_user_data());
  pbl_test_assert_eq(s_imaging_request_count, 2);
  pbl_test_assert_eq(s_imaging_request_token, 3);
#endif
}

PBL_TEST(music, album_art_success_does_not_duplicate_request) {
#if MUSIC_ALBUM_ART_SUPPORTED
  prv_set_now_playing("Track One", "Artist");
  s_music_now_playing_generation = 1;
  s_imaging_supported = true;
  s_prefs_music_show_album_art = true;
  prv_launch_app_and_render();
  pbl_test_assert_eq(s_imaging_request_count, 1);

  s_album_art_current = true;
  void *event = music_event_datum(PebbleMediaEventTypeAlbumArtUpdated, 0);
  prv_music_event_handler(event, nullptr);
  pbl_test_assert_eq(s_imaging_request_count, 1);
#endif
}

PBL_TEST(music, playing_album_art) {
#if MUSIC_ALBUM_ART_SUPPORTED
  prv_set_now_playing("Crumbling Castle", "King Gizzard & The Lizard Wizard");
  s_music_play_state = MusicPlayStatePlaying;
  s_music_track_pos_ms = 75 * 1000;
  s_music_track_length_ms = 644 * 1000;
  s_music_progress_supported = true;
  s_music_now_playing_generation = 1;
  s_imaging_supported = true;
  s_prefs_music_show_album_art = true;
  prv_receive_album_art();

  prv_launch_app_and_render();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
#endif
}

// Art that arrives after launch (the normal fetch flow) must produce the same screen as art that
// was already cached at launch.
PBL_TEST(music, album_art_shown_when_received) {
#if MUSIC_ALBUM_ART_SUPPORTED
  prv_set_now_playing("Crumbling Castle", "King Gizzard & The Lizard Wizard");
  s_music_play_state = MusicPlayStatePlaying;
  s_music_track_pos_ms = 75 * 1000;
  s_music_track_length_ms = 644 * 1000;
  s_music_progress_supported = true;
  s_music_now_playing_generation = 1;
  s_imaging_supported = true;
  s_prefs_music_show_album_art = true;

  prv_launch_app_and_render();
  pbl_test_assert_eq(s_imaging_request_count, 1);

  prv_receive_album_art();
  void *event = music_event_datum(PebbleMediaEventTypeAlbumArtUpdated, 0);
  prv_music_event_handler(event, nullptr);

  prv_render();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap,
                                TEST_NAMED_PBI_FILE("test_music__playing_album_art")));
#endif
}

// Toggling the pref off from the phone while the app is open must land exactly on the stock
// no-art screen — the test_music__playing baseline, hence that test's now-playing metadata.
PBL_TEST(music, album_art_pref_toggled_off) {
#if MUSIC_ALBUM_ART_SUPPORTED
  prv_set_now_playing("Just Like Heaven", "The Cure");
  s_music_play_state = MusicPlayStatePlaying;
  s_music_track_pos_ms = 75 * 1000;
  s_music_track_length_ms = 245 * 1000;
  s_music_progress_supported = true;
  s_music_now_playing_generation = 1;
  s_imaging_supported = true;
  s_prefs_music_show_album_art = true;
  prv_receive_album_art();

  prv_launch_app_and_render();

  s_prefs_music_show_album_art = false;
  prv_pref_change_handler(MUSIC_SHOW_ALBUM_ART_PREF_KEY, nullptr);

  prv_render();
  pbl_test_check(
      gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_NAMED_PBI_FILE("test_music__playing")));
#endif
}

PBL_TEST(music, left_hand_content_stays_beside_bar) {
  s_left_handed = true;
  prv_set_now_playing("Just Like Heaven", "The Cure");
  s_music_play_state = MusicPlayStatePlaying;
  prv_launch_app_and_render();
  MusicAppData *data = app_state_get_user_data();
  pbl_test_assert_eq(data->action_bar.layer.frame.origin.x, 0);
#if PBL_RECT
  GRect icon_frame;
  layer_get_global_frame(&data->cassette_layer.layer, &icon_frame);
  pbl_test_assert_eq(icon_frame.origin.x, ACTION_BAR_WIDTH + prv_config()->horizontal_margin);
  pbl_test_assert_eq(data->artist_text_layer.layer.frame.origin.x,
                     ACTION_BAR_WIDTH + prv_config()->horizontal_margin);
#endif
}

PBL_TEST(music, left_hand_album_art_uses_content_bounds) {
#if PBL_RECT && MUSIC_ALBUM_ART_SUPPORTED
  s_left_handed = true;
  prv_set_now_playing("Just Like Heaven", "The Cure");
  s_music_play_state = MusicPlayStatePlaying;
  s_prefs_music_show_album_art = true;
  prv_receive_album_art();
  prv_launch_app_and_render();
  MusicAppData *data = app_state_get_user_data();
  pbl_test_assert(data->has_album_art);
  pbl_test_assert_eq(data->album_art_layer.frame.origin.x, ACTION_BAR_WIDTH);
  pbl_test_assert_eq(grect_get_max_x(&data->album_art_layer.frame), PBL_DISPLAY_WIDTH);
  pbl_test_assert_eq(data->artist_text_layer.layer.frame.origin.x, ACTION_BAR_WIDTH);
  const GRect title = prv_art_title_rect();
  pbl_test_assert_eq(grect_get_max_x(&title), PBL_DISPLAY_WIDTH - 7);
#endif
}

PBL_TEST(music, left_hand_playing) {
  s_left_handed = true;
  prv_set_now_playing("Just Like Heaven", "The Cure");
  s_music_play_state = MusicPlayStatePlaying;
  s_music_track_pos_ms = 75 * 1000;
  s_music_track_length_ms = 245 * 1000;
  s_music_progress_supported = true;

  prv_launch_app_and_render();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(music, left_hand_playing_long_text) {
  s_left_handed = true;
  prv_set_now_playing("It Could Be The First Day Of Springtime", "Godspeed You! Black Emperor");
  s_music_play_state = MusicPlayStatePlaying;
  s_music_track_pos_ms = 754 * 1000;
  s_music_track_length_ms = 3945 * 1000;
  s_music_progress_supported = true;

  prv_launch_app_and_render();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
}

PBL_TEST(music, left_hand_playing_album_art) {
#if MUSIC_ALBUM_ART_SUPPORTED
  s_left_handed = true;
  prv_set_now_playing("Crumbling Castle", "King Gizzard & The Lizard Wizard");
  s_music_play_state = MusicPlayStatePlaying;
  s_music_track_pos_ms = 75 * 1000;
  s_music_track_length_ms = 644 * 1000;
  s_music_progress_supported = true;
  s_music_now_playing_generation = 1;
  s_imaging_supported = true;
  s_prefs_music_show_album_art = true;
  prv_receive_album_art();

  prv_launch_app_and_render();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
#endif
}

// Black-and-white screens are drawn light and inverted as a whole
PBL_TEST(music, bw_dark_mode) {
#if PBL_BW
  system_theme_set_dark_mode(true);
  prv_set_now_playing("Just Like Heaven", "The Cure");
  s_music_play_state = MusicPlayStatePlaying;
  s_music_track_pos_ms = 75 * 1000;
  s_music_track_length_ms = 245 * 1000;
  s_music_progress_supported = true;
  prv_launch_app_and_render();
  pbl_test_check(gbitmap_pbi_eq(&s_ctx.gcontext.dest_bitmap, TEST_PBI_FILE));
  system_theme_set_dark_mode(false);
#endif
}

static void prv_send_touch(TouchEventType type, int16_t x, int16_t y, bool non_navigational) {
  pbl_test_assert(s_touch_handler != nullptr);
  const TouchEvent event = {
    .type = type,
    .non_navigational = non_navigational,
    .x = x,
    .y = y,
  };
  s_touch_handler(&event, s_touch_context);
}

PBL_TEST(music, touch_volume_subscription_gating) {
  prv_set_now_playing("Just Like Heaven", "The Cure");
  s_music_play_state = MusicPlayStatePlaying;

  // Default: touch nav ON, mobile pref OFF -> must not subscribe (keeps touch nav bridge working).
  prv_launch_app_and_render();
  pbl_test_assert(s_touch_handler == nullptr);
  pbl_test_assert_eq(s_touch_subscribe_count, 0);

  // Mobile pref ON, but Touch Navigation still ON -> still must not subscribe.
  s_prefs_music_touch_volume_controls = true;
  prv_pref_change_handler("musicTouchVolumeControls", nullptr);
  pbl_test_assert(s_touch_handler == nullptr);

  // Turn Touch Navigation OFF (Touchscreen stays ON) -> subscribes immediately.
  s_touch_nav_menu_enabled = false;
  prv_pref_change_handler("touchNavMenuEnabled", nullptr);
  pbl_test_assert(s_touch_handler != nullptr);
  pbl_test_assert_eq(s_touch_subscribe_count, 1);

  // Turn Touchscreen OFF -> unsubscribes.
  s_touch_globally_enabled = false;
  prv_pref_change_handler("touchEnabled", nullptr);
  pbl_test_assert(s_touch_handler == nullptr);
  pbl_test_assert_eq(s_touch_unsubscribe_count, 1);

  // Turn Touchscreen back ON -> re-subscribes.
  s_touch_globally_enabled = true;
  prv_pref_change_handler("touchEnabled", nullptr);
  pbl_test_assert(s_touch_handler != nullptr);
  pbl_test_assert_eq(s_touch_subscribe_count, 2);

  // Window disappears (e.g. covered by no-music window) -> unsubscribes; reappears -> subscribes.
  MusicAppData *data = app_state_get_user_data();
  window_set_on_screen(&data->window, false, true);
  pbl_test_assert(s_touch_handler == nullptr);
  window_set_on_screen(&data->window, true, true);
  pbl_test_assert(s_touch_handler != nullptr);

  // App deinit always cleans up the subscription.
  prv_handle_deinit();
  pbl_test_assert(s_touch_handler == nullptr);
}

PBL_TEST(music, touch_volume_slide_on_action_bar) {
  prv_set_now_playing("Just Like Heaven", "The Cure");
  s_music_play_state = MusicPlayStatePlaying;
  s_touch_globally_enabled = true;
  s_touch_nav_menu_enabled = false;
  s_prefs_music_touch_volume_controls = true;

  prv_launch_app_and_render();
  pbl_test_assert(s_touch_handler != nullptr);

  const int16_t bar_x = PBL_DISPLAY_WIDTH - (ACTION_BAR_WIDTH / 2);
  const int16_t mid_y = PBL_DISPLAY_HEIGHT / 2;

  // One long swipe up sends strictly one VolumeUp command.
  prv_send_touch(TouchEvent_Touchdown, bar_x, mid_y, false);
  prv_send_touch(TouchEvent_PositionUpdate, bar_x, mid_y - TOUCH_VOLUME_SWIPE_THRESHOLD_PX, false);
  prv_send_touch(TouchEvent_PositionUpdate, bar_x, mid_y - 3 * TOUCH_VOLUME_SWIPE_THRESHOLD_PX,
                 false);
  prv_send_touch(TouchEvent_Liftoff, bar_x, mid_y - 3 * TOUCH_VOLUME_SWIPE_THRESHOLD_PX, false);
  pbl_test_assert_eq(s_sent_command_count, 1);
  pbl_test_assert_eq(s_sent_commands[0], MusicCommandVolumeUp);

  // A second swipe down sends one VolumeDown command.
  s_sent_command_count = 0;
  prv_send_touch(TouchEvent_Touchdown, bar_x, mid_y, false);
  prv_send_touch(TouchEvent_PositionUpdate, bar_x, mid_y + TOUCH_VOLUME_SWIPE_THRESHOLD_PX, false);
  prv_send_touch(TouchEvent_PositionUpdate, bar_x, mid_y + 2 * TOUCH_VOLUME_SWIPE_THRESHOLD_PX,
                 false);
  prv_send_touch(TouchEvent_Liftoff, bar_x, mid_y + 2 * TOUCH_VOLUME_SWIPE_THRESHOLD_PX, false);
  pbl_test_assert_eq(s_sent_command_count, 1);
  pbl_test_assert_eq(s_sent_commands[0], MusicCommandVolumeDown);

  // Short tap without crossing threshold is ignored.
  s_sent_command_count = 0;
  prv_send_touch(TouchEvent_Touchdown, bar_x, mid_y, false);
  prv_send_touch(TouchEvent_PositionUpdate, bar_x, mid_y - 5, false);
  prv_send_touch(TouchEvent_Liftoff, bar_x, mid_y - 5, false);
  pbl_test_assert_eq(s_sent_command_count, 0);

  // Touch outside the action bar (content area) is ignored.
  const int16_t content_x = ACTION_BAR_WIDTH / 2;
  prv_send_touch(TouchEvent_Touchdown, content_x, mid_y, false);
  prv_send_touch(TouchEvent_PositionUpdate, content_x, mid_y - 2 * TOUCH_VOLUME_SWIPE_THRESHOLD_PX,
                 false);
  prv_send_touch(TouchEvent_Liftoff, content_x, mid_y - 2 * TOUCH_VOLUME_SWIPE_THRESHOLD_PX, false);
  pbl_test_assert_eq(s_sent_command_count, 0);

  // Unarmed (non_navigational) touch on the bar is ignored.
  prv_send_touch(TouchEvent_Touchdown, bar_x, mid_y, true);
  prv_send_touch(TouchEvent_PositionUpdate, bar_x, mid_y - 2 * TOUCH_VOLUME_SWIPE_THRESHOLD_PX,
                 true);
  prv_send_touch(TouchEvent_Liftoff, bar_x, mid_y - 2 * TOUCH_VOLUME_SWIPE_THRESHOLD_PX, true);
  pbl_test_assert_eq(s_sent_command_count, 0);

  // Horizontal swipe starting on the bar cancels without changing volume.
  prv_send_touch(TouchEvent_Touchdown, bar_x, mid_y, false);
  prv_send_touch(TouchEvent_PositionUpdate, bar_x - (TOUCH_VOLUME_SWIPE_THRESHOLD_PX + 5), mid_y,
                 false);
  prv_send_touch(TouchEvent_PositionUpdate, bar_x - (TOUCH_VOLUME_SWIPE_THRESHOLD_PX + 5),
                 mid_y - 2 * TOUCH_VOLUME_SWIPE_THRESHOLD_PX, false);
  prv_send_touch(TouchEvent_Liftoff, bar_x - (TOUCH_VOLUME_SWIPE_THRESHOLD_PX + 5),
                 mid_y - 2 * TOUCH_VOLUME_SWIPE_THRESHOLD_PX, false);
  pbl_test_assert_eq(s_sent_command_count, 0);

  prv_handle_deinit();
}

PBL_TEST(music, touch_volume_slide_left_handed) {
  s_left_handed = true;
  prv_set_now_playing("Just Like Heaven", "The Cure");
  s_music_play_state = MusicPlayStatePlaying;
  s_touch_globally_enabled = true;
  s_touch_nav_menu_enabled = false;
  s_prefs_music_touch_volume_controls = true;

  prv_launch_app_and_render();
  pbl_test_assert(s_touch_handler != nullptr);

  const int16_t left_bar_x = ACTION_BAR_WIDTH / 2;
  const int16_t right_x = PBL_DISPLAY_WIDTH - (ACTION_BAR_WIDTH / 2);
  const int16_t mid_y = PBL_DISPLAY_HEIGHT / 2;

  // Right side is now content, not the action bar -> ignored.
  prv_send_touch(TouchEvent_Touchdown, right_x, mid_y, false);
  prv_send_touch(TouchEvent_PositionUpdate, right_x, mid_y - TOUCH_VOLUME_SWIPE_THRESHOLD_PX,
                 false);
  prv_send_touch(TouchEvent_Liftoff, right_x, mid_y - TOUCH_VOLUME_SWIPE_THRESHOLD_PX, false);
  pbl_test_assert_eq(s_sent_command_count, 0);

  // Left side is the action bar -> slide up sends VolumeUp.
  prv_send_touch(TouchEvent_Touchdown, left_bar_x, mid_y, false);
  prv_send_touch(TouchEvent_PositionUpdate, left_bar_x, mid_y - TOUCH_VOLUME_SWIPE_THRESHOLD_PX,
                 false);
  prv_send_touch(TouchEvent_Liftoff, left_bar_x, mid_y - TOUCH_VOLUME_SWIPE_THRESHOLD_PX, false);
  pbl_test_assert_eq(s_sent_command_count, 1);
  pbl_test_assert_eq(s_sent_commands[0], MusicCommandVolumeUp);

  prv_handle_deinit();
}
