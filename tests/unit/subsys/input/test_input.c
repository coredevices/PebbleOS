/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/input/input.h>

#include <pbl_test.h>

#define MAX_EVENTS 8

struct listener {
  struct pbl_input_event events[MAX_EVENTS];
  int count;
};

static struct listener s_first;
static struct listener s_second;

static void prv_record(const struct pbl_input_event *evt, void *user_data) {
  struct listener *l = user_data;

  pbl_test_assert(l->count < MAX_EVENTS);
  l->events[l->count++] = *evt;
}

static void prv_record_second(const struct pbl_input_event *evt, void *user_data) {
  prv_record(evt, user_data);
}

PBL_INPUT_CALLBACK_DEFINE(prv_record, &s_first);
PBL_INPUT_CALLBACK_DEFINE(prv_record_second, &s_second);

PBL_TEST_SETUP(input) {
  s_first = (struct listener){0};
  s_second = (struct listener){0};
}

static void prv_assert_event(const struct pbl_input_event *evt, enum pbl_input_type type,
                             uint16_t code, int32_t value, bool sync) {
  pbl_test_assert_eq(evt->type, type);
  pbl_test_assert_eq(evt->code, code);
  pbl_test_assert_eq(evt->value, value);
  pbl_test_assert_eq((bool)(evt->sync), (bool)(sync));
}

PBL_TEST(input, key_reaches_every_listener) {
  pbl_input_report_key(PBL_INPUT_KEY_SELECT, true, true);

  pbl_test_assert_eq(s_first.count, 1);
  pbl_test_assert_eq(s_second.count, 1);
  prv_assert_event(&s_first.events[0], PBL_INPUT_EV_KEY, PBL_INPUT_KEY_SELECT, 1, true);
  prv_assert_event(&s_second.events[0], PBL_INPUT_EV_KEY, PBL_INPUT_KEY_SELECT, 1, true);
}

PBL_TEST(input, report_keeps_order) {
  pbl_input_report_key(PBL_INPUT_BTN_TOUCH, true, false);
  pbl_input_report_abs(PBL_INPUT_ABS_X, 12, false);
  pbl_input_report_abs(PBL_INPUT_ABS_Y, -3, false);
  pbl_input_report_ges(PBL_INPUT_GES_PALM, true);

  pbl_test_assert_eq(s_first.count, 4);
  prv_assert_event(&s_first.events[0], PBL_INPUT_EV_KEY, PBL_INPUT_BTN_TOUCH, 1, false);
  prv_assert_event(&s_first.events[1], PBL_INPUT_EV_ABS, PBL_INPUT_ABS_X, 12, false);
  prv_assert_event(&s_first.events[2], PBL_INPUT_EV_ABS, PBL_INPUT_ABS_Y, -3, false);
  prv_assert_event(&s_first.events[3], PBL_INPUT_EV_GES, PBL_INPUT_GES_PALM, 0, true);
}
