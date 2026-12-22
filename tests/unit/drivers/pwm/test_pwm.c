/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/pwm/driver.h>

#include <pbl_test.h>

static int s_applies;
static int s_apply_ret;
static uint8_t s_channel;
static struct pbl_pwm_state s_applied;
static size_t s_num;

static int prv_apply(const struct pbl_pwm_controller *ctrl, uint8_t channel,
                     const struct pbl_pwm_state *state) {
  s_applies++;
  s_channel = channel;
  s_applied = *state;
  return s_apply_ret;
}

static int prv_play_sequence(const struct pbl_pwm_controller *ctrl, uint8_t channel,
                             const struct pbl_pwm_state *state, uint32_t *duty_cycles, size_t num) {
  s_applies++;
  s_channel = channel;
  s_applied = *state;
  s_num = num;
  return s_apply_ret;
}

static const struct pbl_pwm_controller_ops s_ops = {
  .apply = prv_apply,
  .play_sequence = prv_play_sequence,
};

PBL_PWM_CONTROLLER_STATE_DEFINE(s_ctrl, 2);
static const struct pbl_pwm_controller s_ctrl =
    PBL_PWM_CONTROLLER_INIT(s_ctrl, "pwm", nullptr, nullptr, &s_ops);

static const struct pbl_pwm s_pwm = PBL_PWM(&s_ctrl, 1, PBL_PWM_HZ(1000), 0);
static const struct pbl_pwm s_inv =
    PBL_PWM(&s_ctrl, 0, PBL_PWM_USEC(50), PBL_PWM_POLARITY_INVERTED);
static const struct pbl_pwm s_bad = PBL_PWM(&s_ctrl, 2, PBL_PWM_HZ(1000), 0);

PBL_TEST_SETUP(pwm) {
  s_ctrl_device_state = (struct pbl_device_state){0};
  s_ctrl_pwm_states[0] = (struct pbl_pwm_state){0};
  s_ctrl_pwm_states[1] = (struct pbl_pwm_state){0};
  s_applies = 0;
  s_apply_ret = 0;
  s_channel = UINT8_MAX;
  s_applied = (struct pbl_pwm_state){0};
}

PBL_TEST(pwm, init_state_from_spec) {
  struct pbl_pwm_state state;

  s_ctrl_pwm_states[1] = (struct pbl_pwm_state){
    .period = 1,
    .duty_cycle = 1,
    .polarity = PBL_PWM_POLARITY_INVERSED,
    .enabled = true
  };
  pbl_pwm_init_state(&s_pwm, &state);
  pbl_test_assert_eq(state.period, 1000000);
  pbl_test_assert_eq(state.duty_cycle, 0);
  pbl_test_assert_eq(state.polarity, PBL_PWM_POLARITY_NORMAL);
  pbl_test_assert(state.enabled);

  pbl_pwm_init_state(&s_inv, &state);
  pbl_test_assert_eq(state.period, 50000);
  pbl_test_assert_eq(state.polarity, PBL_PWM_POLARITY_INVERSED);
  pbl_test_assert(!state.enabled);
}

PBL_TEST(pwm, relative_duty_cycle) {
  struct pbl_pwm_state state = {.period = 1000};

  pbl_test_assert_eq(pbl_pwm_set_relative_duty_cycle(&state, 50, 100), 0);
  pbl_test_assert_eq(state.duty_cycle, 500);
  pbl_test_assert_eq(pbl_pwm_set_relative_duty_cycle(&state, 1, 3), 0);
  pbl_test_assert_eq(state.duty_cycle, 333);
  pbl_test_assert_eq(pbl_pwm_set_relative_duty_cycle(&state, 2, 3), 0);
  pbl_test_assert_eq(state.duty_cycle, 667);
  pbl_test_assert_eq(pbl_pwm_set_relative_duty_cycle(&state, 3, 3), 0);
  pbl_test_assert_eq(state.duty_cycle, 1000);

  state.period = UINT32_MAX;
  pbl_test_assert_eq(pbl_pwm_set_relative_duty_cycle(&state, UINT32_MAX, UINT32_MAX), 0);
  pbl_test_assert_eq(state.duty_cycle, UINT32_MAX);
}

PBL_TEST(pwm, relative_duty_cycle_invalid) {
  struct pbl_pwm_state state = {.period = 1000, .duty_cycle = 5};

  pbl_test_assert_eq(pbl_pwm_set_relative_duty_cycle(&state, 1, 0), -EINVAL);
  pbl_test_assert_eq(pbl_pwm_set_relative_duty_cycle(&state, 101, 100), -EINVAL);
  pbl_test_assert_eq(state.duty_cycle, 5);
}

PBL_TEST(pwm, apply) {
  struct pbl_pwm_state state;
  struct pbl_pwm_state cur;

  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
  pbl_pwm_init_state(&s_pwm, &state);
  pbl_test_assert_eq(pbl_pwm_set_relative_duty_cycle(&state, 1, 4), 0);
  state.enabled = true;

  pbl_test_assert_eq(pbl_pwm_apply(&s_pwm, &state), 0);
  pbl_test_assert_eq(s_applies, 1);
  pbl_test_assert_eq(s_channel, 1);
  pbl_test_assert_eq(s_applied.duty_cycle, 250000);
  pbl_test_assert(s_applied.enabled);

  pbl_pwm_get_state(&s_pwm, &cur);
  pbl_test_assert_mem_eq(&cur, &state, sizeof(cur));
}

PBL_TEST(pwm, apply_same_state_skipped) {
  struct pbl_pwm_state state;

  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
  pbl_pwm_init_state(&s_pwm, &state);
  state.enabled = true;
  pbl_test_assert_eq(pbl_pwm_apply(&s_pwm, &state), 0);
  pbl_test_assert_eq(pbl_pwm_apply(&s_pwm, &state), 0);
  pbl_test_assert_eq(s_applies, 1);

  state.duty_cycle = 1;
  pbl_test_assert_eq(pbl_pwm_apply(&s_pwm, &state), 0);
  state.polarity = PBL_PWM_POLARITY_INVERSED;
  pbl_test_assert_eq(pbl_pwm_apply(&s_pwm, &state), 0);
  state.period = 2000000;
  pbl_test_assert_eq(pbl_pwm_apply(&s_pwm, &state), 0);
  state.enabled = false;
  pbl_test_assert_eq(pbl_pwm_apply(&s_pwm, &state), 0);
  pbl_test_assert_eq(s_applies, 5);
}

PBL_TEST(pwm, apply_error_keeps_state) {
  struct pbl_pwm_state state;
  struct pbl_pwm_state cur;

  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
  pbl_pwm_init_state(&s_pwm, &state);
  state.enabled = true;
  s_apply_ret = -EIO;
  pbl_test_assert_eq(pbl_pwm_apply(&s_pwm, &state), -EIO);
  pbl_pwm_get_state(&s_pwm, &cur);
  pbl_test_assert_eq(cur.period, 0);
  pbl_test_assert(!cur.enabled);
}

PBL_TEST(pwm, apply_invalid) {
  struct pbl_pwm_state state;

  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
  pbl_pwm_init_state(&s_pwm, &state);

  pbl_test_assert_eq(pbl_pwm_apply(&s_bad, &state), -EINVAL);

  state.period = 0;
  pbl_test_assert_eq(pbl_pwm_apply(&s_pwm, &state), -EINVAL);

  pbl_pwm_init_state(&s_pwm, &state);
  state.duty_cycle = state.period + 1U;
  pbl_test_assert_eq(pbl_pwm_apply(&s_pwm, &state), -EINVAL);

  pbl_pwm_init_state(&s_pwm, &state);
  state.polarity = (enum pbl_pwm_polarity)7;
  pbl_test_assert_eq(pbl_pwm_apply(&s_pwm, &state), -EINVAL);

  pbl_test_assert_eq(s_applies, 0);
}

PBL_TEST(pwm, not_ready) {
  struct pbl_pwm_state state;

  pbl_pwm_init_state(&s_pwm, &state);
  pbl_test_assert_eq(pbl_pwm_apply(&s_pwm, &state), -ENODEV);
  pbl_test_assert_eq(pbl_pwm_disable(&s_pwm), -ENODEV);
  pbl_test_assert_eq(s_applies, 0);
}

PBL_TEST(pwm, disable) {
  struct pbl_pwm_state state;
  struct pbl_pwm_state cur;

  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
  pbl_test_assert_eq(pbl_pwm_disable(&s_pwm), 0);
  pbl_test_assert_eq(s_applies, 0);

  pbl_pwm_init_state(&s_pwm, &state);
  pbl_test_assert_eq(pbl_pwm_set_relative_duty_cycle(&state, 1, 2), 0);
  state.enabled = true;
  pbl_test_assert_eq(pbl_pwm_apply(&s_pwm, &state), 0);

  pbl_test_assert_eq(pbl_pwm_disable(&s_pwm), 0);
  pbl_test_assert_eq(s_applies, 2);
  pbl_test_assert(!s_applied.enabled);
  pbl_test_assert_eq(s_applied.period, state.period);
  pbl_test_assert_eq(s_applied.duty_cycle, state.duty_cycle);
  pbl_pwm_get_state(&s_pwm, &cur);
  pbl_test_assert(!cur.enabled);

  pbl_test_assert_eq(pbl_pwm_disable(&s_pwm), 0);
  pbl_test_assert_eq(s_applies, 2);
}

PBL_TEST(pwm, disable_invalid_channel) {
  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
  pbl_test_assert_eq(pbl_pwm_disable(&s_bad), -EINVAL);
}

PBL_TEST(pwm, invalid_channel_state) {
  struct pbl_pwm_state state = {.period = 1, .duty_cycle = 1, .enabled = true};

  pbl_pwm_get_state(&s_bad, &state);
  pbl_test_assert_eq(state.period, 0);
  pbl_test_assert_eq(state.duty_cycle, 0);
  pbl_test_assert(!state.enabled);

  pbl_pwm_init_state(&s_bad, &state);
  pbl_test_assert_eq(state.period, 1000000);
  pbl_test_assert(!state.enabled);

  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
  pbl_test_assert_eq(pbl_pwm_apply(&s_bad, &state), -EINVAL);
}

PBL_TEST(pwm, sequence) {
  uint32_t seq[] = {100, 1000000, 0};

  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
  pbl_test_assert_eq(pbl_pwm_play_sequence(&s_pwm, seq, 3), 0);
  pbl_test_assert_eq(s_applies, 1);
  pbl_test_assert_eq(s_channel, 1);
  pbl_test_assert_eq(s_applied.period, 1000000);
  pbl_test_assert_eq(s_num, 3);

  s_apply_ret = -EIO;
  pbl_test_assert_eq(pbl_pwm_play_sequence(&s_pwm, seq, 3), -EIO);
}

PBL_TEST(pwm, sequence_invalid) {
  uint32_t seq[] = {100, 1000001, 0};

  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
  pbl_test_assert_eq(pbl_pwm_play_sequence(&s_bad, seq, 1), -EINVAL);
  pbl_test_assert_eq(pbl_pwm_play_sequence(&s_pwm, seq, 0), -EINVAL);
  pbl_test_assert_eq(pbl_pwm_play_sequence(&s_pwm, seq, 1), -EINVAL);
  pbl_test_assert_eq(pbl_pwm_play_sequence(&s_pwm, seq, 3), -EINVAL);

  s_ctrl_pwm_states[1].enabled = true;
  seq[1] = 0;
  pbl_test_assert_eq(pbl_pwm_play_sequence(&s_pwm, seq, 3), -EBUSY);
  pbl_test_assert_eq(s_applies, 0);
}
