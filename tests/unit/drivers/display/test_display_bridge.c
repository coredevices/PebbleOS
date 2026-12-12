/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/display/bridge/driver.h>

#include <pbl_test.h>

static int s_refreshes;
static int s_tears;
static int s_ret;
static bool s_hold;
static pbl_display_bridge_event_cb_t s_cb;
static void *s_cb_arg;

static int prv_refresh(const struct pbl_display_bridge *bridge) {
  s_refreshes++;
  return s_ret;
}

static void prv_hold(const struct pbl_display_bridge *bridge, bool hold) {
  s_hold = hold;
}

static int prv_request_tear(const struct pbl_display_bridge *bridge) {
  s_tears++;
  return s_ret;
}

static void prv_set_event_cb(const struct pbl_display_bridge *bridge,
                             pbl_display_bridge_event_cb_t cb, void *arg) {
  s_cb = cb;
  s_cb_arg = arg;
}

static const struct pbl_display_bridge_ops s_ops = {
  .refresh = prv_refresh,
  .hold = prv_hold,
  .request_tear = prv_request_tear,
  .set_event_cb = prv_set_event_cb,
};

PBL_DEVICE_STATE_DEFINE(s_bridge);
static const struct pbl_display_bridge s_bridge =
    PBL_DISPLAY_BRIDGE_INIT(s_bridge, "bridge", nullptr, &s_ops);

static void prv_event(enum pbl_display_bridge_event event, void *arg) {
}

PBL_TEST_SETUP(display_bridge) {
  s_bridge_device_state = (struct pbl_device_state){0};
  s_refreshes = 0;
  s_tears = 0;
  s_ret = 0;
  s_hold = false;
  s_cb = nullptr;
  s_cb_arg = nullptr;
}

PBL_TEST(display_bridge, set_event_cb_needs_ready_device) {
  int arg;

  pbl_test_assert_eq(pbl_display_bridge_set_event_cb(&s_bridge, prv_event, &arg), -ENODEV);
  pbl_test_assert_ptr_eq(s_cb, nullptr);

  pbl_test_assert_eq(pbl_device_init(&s_bridge.dev), 0);
  pbl_test_assert_eq(pbl_display_bridge_set_event_cb(&s_bridge, prv_event, &arg), 0);
  pbl_test_assert_ptr_eq(s_cb, prv_event);
  pbl_test_assert_ptr_eq(s_cb_arg, &arg);
}

PBL_TEST(display_bridge, ops_reach_driver) {
  pbl_test_assert_eq(pbl_device_init(&s_bridge.dev), 0);
  s_ret = -EBUSY;
  pbl_test_assert_eq(pbl_display_bridge_refresh(&s_bridge), -EBUSY);
  pbl_test_assert_eq(pbl_display_bridge_request_tear(&s_bridge), -EBUSY);
  pbl_display_bridge_hold(&s_bridge, true);
  pbl_test_assert(s_hold);
  pbl_display_bridge_hold(&s_bridge, false);
  pbl_test_assert(!s_hold);
  pbl_test_assert_eq(s_refreshes, 1);
  pbl_test_assert_eq(s_tears, 1);
}
