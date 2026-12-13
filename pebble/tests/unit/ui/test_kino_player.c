/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/graphics/ui/kino/kino_player.h>
#include <pebble/graphics/ui/kino/kino_reel.h>
#include <pebble/graphics/ui/kino/kino_reel_custom.h>
#include <pebble/graphics/ui/kino/kino_reel_pdci.h>
#include <subsys/graphics/ui/kino/kino_reel_gbitmap.h>
#include <subsys/graphics/ui/kino/kino_reel_gbitmap_sequence.h>
#include <subsys/graphics/ui/kino/kino_reel_pdcs.h>

// Fakes
////////////////////////////////////
#include <fake_resource_syscalls.h>

// Stubs
////////////////////////////////////

void graphics_context_move_draw_box(GContext *ctx, GPoint offset) {
}
typedef uint16_t ResourceId;
const uint8_t *resource_get_builtin_bytes(ResAppNum app_num, uint32_t resource_id,
                                          uint32_t *num_bytes_out) {
  return nullptr;
}

typedef struct TestReelData {
  uint32_t elapsed_ms;
  uint32_t duration_ms;
} TestReelData;

static int s_num_destructor_calls;

static void prv_destructor(KinoReel *reel) {
  s_num_destructor_calls++;
  free(kino_reel_custom_get_data(reel));
}

static uint32_t prv_elapsed_getter(KinoReel *reel) {
  return ((TestReelData *)kino_reel_custom_get_data(reel))->elapsed_ms;
}

static bool prv_elapsed_setter(KinoReel *reel, uint32_t elapsed_ms) {
  ((TestReelData *)kino_reel_custom_get_data(reel))->elapsed_ms = elapsed_ms;
  return true;
}

static uint32_t prv_duration_getter(KinoReel *reel) {
  return ((TestReelData *)kino_reel_custom_get_data(reel))->duration_ms;
}

static struct TestReelData *test_reel_data;
static KinoReelImpl *test_reel_impl = nullptr;
static KinoReel *test_reel = nullptr;
static KinoPlayer *test_player = nullptr;

// Setup
PBL_TEST_SETUP(kino_player) {
  test_reel_data = malloc(sizeof(TestReelData));
  memset(test_reel_data, 0, sizeof(TestReelData));

  s_num_destructor_calls = 0;

  test_reel_impl = malloc(sizeof(KinoReelImpl));
  *test_reel_impl = (KinoReelImpl){
    .destructor = prv_destructor,
    .set_elapsed = prv_elapsed_setter,
    .get_elapsed = prv_elapsed_getter,
    .get_duration = prv_duration_getter
  };

  test_reel = kino_reel_custom_create(test_reel_impl, test_reel_data);
  pbl_test_assert(test_reel != nullptr);

  test_player = malloc(sizeof(KinoPlayer));
  memset(test_player, 0, sizeof(KinoPlayer));

  kino_player_set_reel(test_player, test_reel, true);
}

// Teardown
PBL_TEST_TEARDOWN(kino_player) {
  kino_reel_destroy(test_reel);
}

// Tests
////////////////////////////////////

extern void prv_play_animation_update(Animation *animation, const AnimationProgress normalized);

PBL_TEST(kino_player, finite_animation_finite_reel_forward) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = 300;
  kino_player_play(test_player);

  animation_set_elapsed(test_player->animation, 1234); // intentionally bad value
  prv_play_animation_update(test_player->animation, ANIMATION_NORMALIZED_MAX * 20 / 300);

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), 20);
}

PBL_TEST(kino_player, create_finite_animation_finite_reel_forward) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = 300;
  Animation *animation = (Animation *)kino_player_create_play_animation(test_player);
  pbl_test_assert_eq(animation_is_scheduled(animation), false);

  animation_schedule(animation);
  animation_set_elapsed(animation, 1234); // intentionally bad value
  prv_play_animation_update(animation, ANIMATION_NORMALIZED_MAX * 20 / 300);

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), 20);
}

PBL_TEST(kino_player, finite_animation_finite_reel_reverse) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = 300;
  kino_player_play(test_player);

  animation_set_reverse(test_player->animation, true);
  animation_set_elapsed(test_player->animation, 1234); // intentionally bad value
  prv_play_animation_update(test_player->animation,
                            ANIMATION_NORMALIZED_MAX - ANIMATION_NORMALIZED_MAX * 20 / 300);

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), 300 - 20);
}

PBL_TEST(kino_player, create_finite_animation_finite_reel_reverse) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = 300;
  Animation *animation = (Animation *)kino_player_create_play_animation(test_player);
  pbl_test_assert_eq(animation_is_scheduled(animation), false);

  animation_schedule(animation);
  animation_set_reverse(animation, true);
  animation_set_elapsed(animation, 1234); // intentionally bad value
  prv_play_animation_update(animation,
                            ANIMATION_NORMALIZED_MAX - ANIMATION_NORMALIZED_MAX * 20 / 300);

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), 300 - 20);
}

PBL_TEST(kino_player, finite_animation_infinite_reel_forward) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = ANIMATION_DURATION_INFINITE;
  kino_player_play(test_player);

  animation_set_elapsed(test_player->animation, 20);
  animation_set_duration(test_player->animation, 300);
  prv_play_animation_update(test_player->animation, 0); // intentionally bad value

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), 20);
}

PBL_TEST(kino_player, create_finite_animation_infinite_reel_forward) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = ANIMATION_DURATION_INFINITE;
  Animation *animation = (Animation *)kino_player_create_play_animation(test_player);
  pbl_test_assert_eq(animation_is_scheduled(animation), false);

  animation_schedule(animation);
  animation_set_elapsed(animation, 20);
  animation_set_duration(animation, 300);
  prv_play_animation_update(animation, 0); // intentionally bad value

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), 20);
}

PBL_TEST(kino_player, infinite_animation_finite_reel_forward) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = 300;
  kino_player_play(test_player);

  animation_set_elapsed(test_player->animation, 20);
  animation_set_duration(test_player->animation, ANIMATION_DURATION_INFINITE);
  prv_play_animation_update(test_player->animation, 0); // intentionally bad value

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), 20);
}

PBL_TEST(kino_player, create_infinite_animation_finite_reel_forward) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = 300;
  Animation *animation = (Animation *)kino_player_create_play_animation(test_player);
  pbl_test_assert_eq(animation_is_scheduled(animation), false);

  animation_schedule(animation);
  animation_set_elapsed(animation, 20);
  animation_set_duration(animation, ANIMATION_DURATION_INFINITE);
  prv_play_animation_update(animation, 0); // intentionally bad value

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), 20);
}

PBL_TEST(kino_player, infinite_animation_infinite_reel_forward) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = ANIMATION_DURATION_INFINITE;
  kino_player_play(test_player);

  animation_set_elapsed(test_player->animation, 20);
  animation_set_duration(test_player->animation, ANIMATION_DURATION_INFINITE);
  prv_play_animation_update(test_player->animation, 0); // intentionally bad value

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), 20);
}

PBL_TEST(kino_player, create_infinite_animation_infinite_reel_forward) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = ANIMATION_DURATION_INFINITE;
  Animation *animation = (Animation *)kino_player_create_play_animation(test_player);
  pbl_test_assert_eq(animation_is_scheduled(animation), false);

  animation_schedule(animation);
  animation_set_elapsed(animation, 20);
  animation_set_duration(animation, ANIMATION_DURATION_INFINITE);
  prv_play_animation_update(animation, 0); // intentionally bad value

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), 20);
}

PBL_TEST(kino_player, infinite_animation_finite_reel_reverse) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = 300;
  kino_player_play(test_player);

  animation_set_reverse(test_player->animation, true);
  animation_set_duration(test_player->animation, ANIMATION_DURATION_INFINITE);
  animation_set_elapsed(test_player->animation, 20);
  prv_play_animation_update(test_player->animation, 0); // intentionally bad value

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), 300 - 20);
}

PBL_TEST(kino_player, create_infinite_animation_finite_reel_reverse) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = 300;
  Animation *animation = (Animation *)kino_player_create_play_animation(test_player);
  pbl_test_assert_eq(animation_is_scheduled(animation), false);

  animation_schedule(animation);
  animation_set_reverse(animation, true);
  animation_set_duration(animation, ANIMATION_DURATION_INFINITE);
  animation_set_elapsed(animation, 20);
  prv_play_animation_update(animation, 0); // intentionally bad value

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), 300 - 20);
}

PBL_TEST(kino_player, finite_animation_infinite_reel_reverse) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = ANIMATION_DURATION_INFINITE;
  kino_player_play(test_player);

  animation_set_reverse(test_player->animation, true);
  animation_set_duration(test_player->animation, 300);
  animation_set_elapsed(test_player->animation, 20);
  prv_play_animation_update(test_player->animation, 0); // intentionally bad value

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), ANIMATION_DURATION_INFINITE);
}

PBL_TEST(kino_player, create_finite_animation_infinite_reel_reverse) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = ANIMATION_DURATION_INFINITE;
  Animation *animation = (Animation *)kino_player_create_play_animation(test_player);
  pbl_test_assert_eq(animation_is_scheduled(animation), false);

  animation_schedule(animation);
  animation_set_reverse(animation, true);
  animation_set_duration(animation, 300);
  animation_set_elapsed(animation, 20);
  prv_play_animation_update(animation, 0); // intentionally bad value

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), ANIMATION_DURATION_INFINITE);
}

PBL_TEST(kino_player, infinite_animation_infinite_reel_reverse) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = ANIMATION_DURATION_INFINITE;
  kino_player_play(test_player);

  animation_set_reverse(test_player->animation, true);
  animation_set_duration(test_player->animation, ANIMATION_DURATION_INFINITE);
  animation_set_elapsed(test_player->animation, 20);
  prv_play_animation_update(test_player->animation, 0); // intentionally bad value

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), ANIMATION_DURATION_INFINITE);
}

PBL_TEST(kino_player, create_infinite_animation_infinite_reel_reverse) {
  // Choose duration and elapsed to have clean division for
  // ANIMATION_NORMALIZED_MAX * elapsed / duration = whole_number
  test_reel_data->duration_ms = ANIMATION_DURATION_INFINITE;
  Animation *animation = (Animation *)kino_player_create_play_animation(test_player);
  pbl_test_assert_eq(animation_is_scheduled(animation), false);

  animation_schedule(animation);
  animation_set_reverse(animation, true);
  animation_set_duration(animation, ANIMATION_DURATION_INFINITE);
  animation_set_elapsed(animation, 20);
  prv_play_animation_update(animation, 0); // intentionally bad value

  pbl_test_assert_eq(kino_reel_get_elapsed(test_reel), ANIMATION_DURATION_INFINITE);
}

PBL_TEST(kino_player, create_animation_is_immutable) {
  test_reel_data->duration_ms = 300;
  Animation *animation = (Animation *)kino_player_create_play_animation(test_player);
  pbl_test_assert_eq(animation_is_scheduled(animation), false);
  pbl_test_assert_eq(animation_is_immutable(animation), true);
}

PBL_TEST(kino_player, create_animation_is_unscheduled_by_play_pause_rewind) {
  test_reel_data->duration_ms = 300;
  Animation *animation = (Animation *)kino_player_create_play_animation(test_player);
  pbl_test_assert_eq(animation_is_scheduled(animation), false);
  animation_schedule(animation);

  // Play plays a new animation
  pbl_test_assert_eq(animation_is_scheduled(animation), true);
  kino_player_play(test_player);
  pbl_test_assert_eq(animation_is_scheduled(animation), false);

  // Create play animation unschedules previous animation
  animation = (Animation *)kino_player_create_play_animation(test_player);
  pbl_test_assert_eq(animation_is_scheduled(animation), false);
  animation_schedule(animation);

  // Pause unschedules the current animation
  pbl_test_assert_eq(animation_is_scheduled(animation), true);
  kino_player_pause(test_player);
  pbl_test_assert_eq(animation_is_scheduled(animation), false);

  animation = (Animation *)kino_player_create_play_animation(test_player);
  pbl_test_assert_eq(animation_is_scheduled(animation), false);
  animation_schedule(animation);

  // Rewind unschedules the current animation
  pbl_test_assert_eq(animation_is_scheduled(animation), true);
  kino_player_rewind(test_player);
  pbl_test_assert_eq(animation_is_scheduled(animation), false);
}

PBL_TEST(kino_player, set_reel_calls_destructor) {
  kino_player_set_reel(test_player, test_reel, true);
  pbl_test_assert_ptr_eq(test_player->reel, test_reel);
  pbl_test_assert_eq(s_num_destructor_calls, 0);

  kino_player_set_reel(test_player, nullptr, true);
  pbl_test_assert_ptr_eq(test_player->reel, nullptr);
  pbl_test_assert_eq(s_num_destructor_calls, 1);

  kino_player_set_reel(test_player, nullptr, true);
  pbl_test_assert_ptr_eq(test_player->reel, nullptr);
  pbl_test_assert_eq(s_num_destructor_calls, 1);

  test_reel = nullptr;
}

PBL_TEST(kino_player, set_reel_does_not_call_destructor) {
  test_player->owns_reel = false;

  kino_player_set_reel(test_player, test_reel, false);
  pbl_test_assert_ptr_eq(test_player->reel, test_reel);
  pbl_test_assert_eq(s_num_destructor_calls, 0);

  kino_player_set_reel(test_player, nullptr, true);
  pbl_test_assert_ptr_eq(test_player->reel, nullptr);
  pbl_test_assert_eq(s_num_destructor_calls, 0);
}
