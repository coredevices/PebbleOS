/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/phy/driver.h>

#include <clar.h>

static bool s_powered;
static int s_listener_calls;

static int prv_power_on(const struct pbl_phy *phy) {
  s_powered = true;
  return 0;
}

static int prv_power_off(const struct pbl_phy *phy) {
  s_powered = false;
  return 0;
}

static int prv_vbus_present(const struct pbl_phy *phy, bool *present) {
  *present = true;
  return 0;
}

static const struct pbl_phy_ops s_ops = {
  .power_on = prv_power_on,
  .power_off = prv_power_off,
  .vbus_present = prv_vbus_present,
};

PBL_PHY_STATE_DEFINE(s_phy);
static const struct pbl_phy s_phy = PBL_PHY_INIT(s_phy, "phy", nullptr, &s_ops);

static void prv_vbus_changed(const struct pbl_phy *phy, struct pbl_phy_listener *listener) {
  s_listener_calls++;
}

void test_phy__initialize(void) {
  s_powered = false;
  s_listener_calls = 0;
  cl_assert_equal_i(pbl_device_init(&s_phy.dev), 0);
}

void test_phy__power(void) {
  bool present = false;

  cl_assert_equal_i(pbl_phy_power_on(&s_phy), 0);
  cl_assert(s_powered);
  cl_assert_equal_i(pbl_phy_vbus_present(&s_phy, &present), 0);
  cl_assert(present);
  cl_assert_equal_i(pbl_phy_power_off(&s_phy), 0);
  cl_assert(!s_powered);
}

void test_phy__listener(void) {
  static struct pbl_phy_listener listener = {.vbus_changed = prv_vbus_changed};

  pbl_phy_add_listener(&s_phy, &listener);
  pbl_phy_report_vbus_changed(&s_phy);
  cl_assert_equal_i(s_listener_calls, 1);
}

void test_phy__none_does_nothing(void) {
  struct pbl_phy_listener listener = {.vbus_changed = prv_vbus_changed};
  bool present = false;

  cl_assert_equal_i(pbl_phy_power_on(nullptr), 0);
  cl_assert_equal_i(pbl_phy_power_off(nullptr), 0);
  cl_assert_equal_i(pbl_phy_vbus_present(nullptr, &present), -ENOTSUP);
  pbl_phy_add_listener(nullptr, &listener);
  cl_assert(!s_powered);
  cl_assert_equal_i(s_listener_calls, 0);
}
