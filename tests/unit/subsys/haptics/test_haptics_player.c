/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/haptics/driver.h>
#include <pbl/haptics/player.h>
#include <pbl/util/bits.h>
#include <pbl/util/size.h>

#include <fake_mutex.h>
#include <fake_work.h>
#include <pbl_test.h>

static uint64_t s_now_ms;

uint64_t pbl_uptime_ms(void) {
  return s_now_ms;
}

// Fake actuators recording what they are told, one with a click and one without primitives

#define CLICK_MS 34U

enum call_type {
  CALL_ON,
  CALL_OFF,
  CALL_PLAY,
};

struct call {
  enum call_type type;
  uint8_t arg;
  uint8_t amplitude;
  uint64_t time_ms;
};

static struct call s_calls[32];
static size_t s_num_calls;

static void prv_record(enum call_type type, uint8_t arg, uint8_t amplitude) {
  pbl_test_assert(s_num_calls < PBL_ARRAY_SIZE(s_calls));
  s_calls[s_num_calls++] = (struct call){
    .type = type,
    .arg = arg,
    .amplitude = amplitude,
    .time_ms = pbl_uptime_ms(),
  };
}

static int prv_init(const struct pbl_haptics *haptics) {
  return 0;
}

static int prv_on(const struct pbl_haptics *haptics, uint8_t amplitude) {
  prv_record(CALL_ON, 0U, amplitude);
  return 0;
}

static int prv_off(const struct pbl_haptics *haptics) {
  prv_record(CALL_OFF, 0U, 0U);
  return 0;
}

static int prv_play(const struct pbl_haptics *haptics, enum pbl_haptics_primitive primitive,
                    uint8_t scale, uint32_t *duration_ms) {
  prv_record(CALL_PLAY, primitive, scale);
  *duration_ms = CLICK_MS;
  return 0;
}

static const struct pbl_haptics_ops s_ops = {
  .init = prv_init,
  .on = prv_on,
  .off = prv_off,
  .play = prv_play,
};

PBL_HAPTICS_STATE_DEFINE(s_lra);
static const struct pbl_haptics s_lra = PBL_HAPTICS_INIT(
    s_lra, "lra", nullptr, &s_ops, .actuator = PBL_HAPTICS_ACTUATOR_LRA,
    .caps = PBL_HAPTICS_CAP_AMPLITUDE, .primitives = PBL_BIT(PBL_HAPTICS_PRIMITIVE_CLICK));

PBL_HAPTICS_STATE_DEFINE(s_erm);
static const struct pbl_haptics s_erm =
    PBL_HAPTICS_INIT(s_erm, "erm", nullptr, &s_ops, .actuator = PBL_HAPTICS_ACTUATOR_ERM);

// Listener

static uint8_t s_amplitudes[32];
static size_t s_num_amplitudes;
static int s_done;
static const struct pbl_haptics_step *s_replay;

static void prv_amplitude(struct pbl_haptics_player *player, uint8_t amplitude) {
  pbl_test_assert(s_num_amplitudes < PBL_ARRAY_SIZE(s_amplitudes));
  s_amplitudes[s_num_amplitudes++] = amplitude;
}

static void prv_done(struct pbl_haptics_player *player) {
  s_done++;
  if (s_replay != nullptr) {
    const struct pbl_haptics_step *steps = s_replay;

    s_replay = nullptr;
    pbl_test_assert_eq(pbl_haptics_player_play(player, steps, 1U), 0);
  }
}

static const struct pbl_haptics_player_listener s_listener = {
  .amplitude = prv_amplitude,
  .done = prv_done,
};

static struct pbl_haptics_player s_player;

//! Runs the pattern to its end, or for @p max_ms.
static void prv_run(uint32_t max_ms) {
  struct pbl_delayed_work *work = fake_work_get_next();
  uint32_t elapsed_ms = 0U;

  while (work != nullptr) {
    const uint32_t timeout_ms = fake_work_timeout_ms(work);

    if (elapsed_ms + timeout_ms > max_ms) {
      s_now_ms += max_ms - elapsed_ms;
      return;
    }

    s_now_ms += timeout_ms;
    elapsed_ms += timeout_ms;
    fake_work_fire(work);
    work = fake_work_get_next();
  }
}

static void prv_assert_call(size_t i, enum call_type type, uint8_t arg, uint8_t amplitude,
                            uint64_t time_ms) {
  pbl_test_assert(i < s_num_calls);
  pbl_test_assert_eq(s_calls[i].type, type);
  pbl_test_assert_eq(s_calls[i].arg, arg);
  pbl_test_assert_eq(s_calls[i].amplitude, amplitude);
  pbl_test_assert_eq(s_calls[i].time_ms, time_ms);
}

PBL_TEST_SETUP(haptics_player) {
  static bool s_init;

  if (!s_init) {
    pbl_test_assert_eq(pbl_device_init(&s_lra.dev), 0);
    pbl_test_assert_eq(pbl_device_init(&s_erm.dev), 0);
    s_init = true;
  }

  s_now_ms = 0U;
  s_num_calls = 0U;
  s_num_amplitudes = 0U;
  s_done = 0;
  s_replay = nullptr;
  pbl_haptics_player_init(&s_player, &s_lra, &s_listener);
}

PBL_TEST_TEARDOWN(haptics_player) {
  fake_work_cleanup();
}

PBL_TEST(haptics_player, plays_steps_on_time) {
  static const struct pbl_haptics_step steps[] = {
    PBL_HAPTICS_STEP_ON(100, 200),
    PBL_HAPTICS_STEP_PAUSE(100),
    PBL_HAPTICS_STEP_ON(50, 300),
    PBL_HAPTICS_STEP_ON(20, 50),
  };

  pbl_test_assert_eq(pbl_haptics_player_play(&s_player, steps, PBL_ARRAY_SIZE(steps)), 0);
  pbl_test_assert(pbl_haptics_player_is_playing(&s_player));
  pbl_test_assert_eq(s_num_calls, 0);

  prv_run(UINT32_MAX);

  pbl_test_assert_eq(s_num_calls, 5);
  prv_assert_call(0, CALL_ON, 0, 100, 0);
  prv_assert_call(1, CALL_OFF, 0, 0, 200);
  prv_assert_call(2, CALL_ON, 0, 50, 300);
  prv_assert_call(3, CALL_ON, 0, 20, 600);
  prv_assert_call(4, CALL_OFF, 0, 0, 650);

  pbl_test_assert(!pbl_haptics_player_is_playing(&s_player));
  pbl_test_assert_eq(s_done, 1);
  pbl_test_assert_eq(s_num_amplitudes, 5);
  pbl_test_assert_eq(s_amplitudes[0], 100);
  pbl_test_assert_eq(s_amplitudes[1], 0);
  pbl_test_assert_eq(s_amplitudes[2], 50);
  pbl_test_assert_eq(s_amplitudes[3], 20);
  pbl_test_assert_eq(s_amplitudes[4], 0);
}

PBL_TEST(haptics_player, late_step_does_not_delay_the_next) {
  static const struct pbl_haptics_step steps[] = {
    PBL_HAPTICS_STEP_ON(100, 100),
    PBL_HAPTICS_STEP_PAUSE(100),
    PBL_HAPTICS_STEP_ON(100, 100),
  };
  struct pbl_delayed_work *work;

  pbl_test_assert_eq(pbl_haptics_player_play(&s_player, steps, PBL_ARRAY_SIZE(steps)), 0);
  fake_work_fire(fake_work_get_next());

  // The pause starts 30 ms late
  work = fake_work_get_next();
  pbl_test_assert_eq(fake_work_timeout_ms(work), 100);
  s_now_ms += 130U;
  fake_work_fire(work);

  work = fake_work_get_next();
  pbl_test_assert_eq(fake_work_timeout_ms(work), 70);
}

PBL_TEST(haptics_player, plays_primitive_for_its_duration) {
  static const struct pbl_haptics_step steps[] = {
    PBL_HAPTICS_STEP_PRIMITIVE(PBL_HAPTICS_PRIMITIVE_CLICK, 80),
    PBL_HAPTICS_STEP_PAUSE(100),
    PBL_HAPTICS_STEP_PRIMITIVE(PBL_HAPTICS_PRIMITIVE_CLICK, 40),
  };

  pbl_test_assert_eq(pbl_haptics_player_play(&s_player, steps, PBL_ARRAY_SIZE(steps)), 0);
  prv_run(UINT32_MAX);

  pbl_test_assert_eq(s_num_calls, 4);
  prv_assert_call(0, CALL_PLAY, PBL_HAPTICS_PRIMITIVE_CLICK, 80, 0);
  prv_assert_call(1, CALL_OFF, 0, 0, CLICK_MS);
  prv_assert_call(2, CALL_PLAY, PBL_HAPTICS_PRIMITIVE_CLICK, 40, CLICK_MS + 100);
  prv_assert_call(3, CALL_OFF, 0, 0, 2 * CLICK_MS + 100);
  pbl_test_assert_eq(s_done, 1);
}

PBL_TEST(haptics_player, missing_primitive_is_a_pulse) {
  static const struct pbl_haptics_step steps[] = {
    PBL_HAPTICS_STEP_PRIMITIVE(PBL_HAPTICS_PRIMITIVE_THUD, 60),
  };

  pbl_test_assert_eq(pbl_haptics_player_play(&s_player, steps, PBL_ARRAY_SIZE(steps)), 0);
  prv_run(UINT32_MAX);

  pbl_test_assert_eq(s_num_calls, 2);
  prv_assert_call(0, CALL_ON, 0, 60, 0);
  prv_assert_call(1, CALL_OFF, 0, 0, 80);
}

PBL_TEST(haptics_player, no_amplitude_control_is_full_amplitude) {
  static const struct pbl_haptics_step steps[] = {
    PBL_HAPTICS_STEP_ON(30, 100),
  };

  pbl_haptics_player_init(&s_player, &s_erm, &s_listener);
  pbl_test_assert_eq(pbl_haptics_player_play(&s_player, steps, PBL_ARRAY_SIZE(steps)), 0);
  prv_run(UINT32_MAX);

  pbl_test_assert_eq(s_num_calls, 2);
  prv_assert_call(0, CALL_ON, 0, PBL_HAPTICS_AMPLITUDE_MAX, 0);
  prv_assert_call(1, CALL_OFF, 0, 0, 100);
}

PBL_TEST(haptics_player, stop_turns_off_without_callbacks) {
  static const struct pbl_haptics_step steps[] = {
    PBL_HAPTICS_STEP_ON(100, 500),
    PBL_HAPTICS_STEP_PAUSE(100),
  };

  pbl_test_assert_eq(pbl_haptics_player_play(&s_player, steps, PBL_ARRAY_SIZE(steps)), 0);
  prv_run(200);
  pbl_test_assert_eq(s_num_amplitudes, 1);

  pbl_haptics_player_stop(&s_player);

  pbl_test_assert(!pbl_haptics_player_is_playing(&s_player));
  pbl_test_assert(fake_work_get_next() == nullptr);
  pbl_test_assert_eq(s_num_calls, 2);
  prv_assert_call(1, CALL_OFF, 0, 0, 200);
  pbl_test_assert_eq(s_num_amplitudes, 1);
  pbl_test_assert_eq(s_done, 0);
}

PBL_TEST(haptics_player, play_replaces_the_pattern) {
  static const struct pbl_haptics_step first[] = {
    PBL_HAPTICS_STEP_ON(100, 500),
  };
  static const struct pbl_haptics_step second[] = {
    PBL_HAPTICS_STEP_ON(40, 100),
  };

  pbl_test_assert_eq(pbl_haptics_player_play(&s_player, first, PBL_ARRAY_SIZE(first)), 0);
  prv_run(200);
  pbl_test_assert_eq(pbl_haptics_player_play(&s_player, second, PBL_ARRAY_SIZE(second)), 0);
  prv_run(UINT32_MAX);

  pbl_test_assert_eq(s_num_calls, 3);
  prv_assert_call(0, CALL_ON, 0, 100, 0);
  prv_assert_call(1, CALL_ON, 0, 40, 200);
  prv_assert_call(2, CALL_OFF, 0, 0, 300);
  pbl_test_assert_eq(s_done, 1);
}

PBL_TEST(haptics_player, done_can_play_again) {
  static const struct pbl_haptics_step steps[] = {
    PBL_HAPTICS_STEP_ON(100, 100),
  };

  s_replay = steps;
  pbl_test_assert_eq(pbl_haptics_player_play(&s_player, steps, PBL_ARRAY_SIZE(steps)), 0);
  prv_run(UINT32_MAX);

  pbl_test_assert_eq(s_done, 2);
  pbl_test_assert_eq(s_num_calls, 4);
  prv_assert_call(2, CALL_ON, 0, 100, 100);
  prv_assert_call(3, CALL_OFF, 0, 0, 200);
}

PBL_TEST(haptics_player, rejects_invalid_steps) {
  static const struct pbl_haptics_step amplitude[] = {
    PBL_HAPTICS_STEP_ON(101, 100),
  };
  static const struct pbl_haptics_step primitive[] = {
    PBL_HAPTICS_STEP_PRIMITIVE(PBL_HAPTICS_PRIMITIVE_COUNT, 100),
  };
  static const struct pbl_haptics_step scale[] = {
    PBL_HAPTICS_STEP_PRIMITIVE(PBL_HAPTICS_PRIMITIVE_CLICK, 0),
  };
  static const struct pbl_haptics_step type[] = {
    {.type = 3U},
  };

  pbl_test_assert_eq(pbl_haptics_player_play(&s_player, amplitude, 1U), -EINVAL);
  pbl_test_assert_eq(pbl_haptics_player_play(&s_player, primitive, 1U), -EINVAL);
  pbl_test_assert_eq(pbl_haptics_player_play(&s_player, scale, 1U), -EINVAL);
  pbl_test_assert_eq(pbl_haptics_player_play(&s_player, type, 1U), -EINVAL);
  pbl_test_assert(!pbl_haptics_player_is_playing(&s_player));
  pbl_test_assert(fake_work_get_next() == nullptr);
}
