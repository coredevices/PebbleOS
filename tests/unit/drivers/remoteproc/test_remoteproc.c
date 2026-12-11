/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/remoteproc/driver.h>

#include <fake_mutex.h>
#include <pbl_test.h>

static int s_starts;
static int s_stops;
static int s_start_ret;

static int prv_start(const struct pbl_rproc *rproc) {
  pbl_mutex_assert_held(&rproc->state->lock, true);
  s_starts++;
  return s_start_ret;
}

static void prv_stop(const struct pbl_rproc *rproc) {
  pbl_mutex_assert_held(&rproc->state->lock, true);
  s_stops++;
}

static int prv_auto_start(const struct pbl_rproc *rproc) {
  s_starts++;
  return s_start_ret;
}

static const struct pbl_rproc_ops s_ops = {
  .start = prv_start,
  .stop = prv_stop,
};

static const struct pbl_rproc_ops s_auto_ops = {
  .start = prv_auto_start,
  .stop = prv_stop,
};

PBL_RPROC_STATE_DEFINE(s_rproc);
static const struct pbl_rproc s_rproc = PBL_RPROC_INIT(s_rproc, "rproc", nullptr, nullptr, &s_ops);

PBL_RPROC_STATE_DEFINE(s_auto);
static const struct pbl_rproc s_auto =
    PBL_RPROC_INIT(s_auto, "auto", nullptr, nullptr, &s_auto_ops);

PBL_TEST_SETUP(remoteproc) {
  s_rproc_device_state = (struct pbl_device_state){0};
  s_auto_device_state = (struct pbl_device_state){0};
  s_rproc_rproc_state.power = 0;
  s_auto_rproc_state.power = 0;
  s_starts = 0;
  s_stops = 0;
  s_start_ret = 0;
}

PBL_TEST_TEARDOWN(remoteproc) {
  fake_mutex_reset(true);
}

PBL_TEST(remoteproc, boot_counts_users) {
  pbl_test_assert_eq(pbl_device_init(&s_rproc.dev), 0);
  pbl_test_assert(!pbl_rproc_is_running(&s_rproc));

  pbl_test_assert_eq(pbl_rproc_boot(&s_rproc), 0);
  pbl_test_assert_eq(pbl_rproc_boot(&s_rproc), 0);
  pbl_test_assert_eq(s_starts, 1);
  pbl_test_assert(pbl_rproc_is_running(&s_rproc));

  pbl_rproc_shutdown(&s_rproc);
  pbl_test_assert_eq(s_stops, 0);
  pbl_test_assert(pbl_rproc_is_running(&s_rproc));

  pbl_rproc_shutdown(&s_rproc);
  pbl_test_assert_eq(s_stops, 1);
  pbl_test_assert(!pbl_rproc_is_running(&s_rproc));
}

PBL_TEST(remoteproc, shutdown_unbalanced) {
  pbl_test_assert_eq(pbl_device_init(&s_rproc.dev), 0);
  pbl_rproc_shutdown(&s_rproc);
  pbl_test_assert_eq(s_stops, 0);
  pbl_test_assert(!pbl_rproc_is_running(&s_rproc));
}

PBL_TEST(remoteproc, boot_failure) {
  pbl_test_assert_eq(pbl_device_init(&s_rproc.dev), 0);
  s_start_ret = -EIO;
  pbl_test_assert_eq(pbl_rproc_boot(&s_rproc), -EIO);
  pbl_test_assert(!pbl_rproc_is_running(&s_rproc));

  s_start_ret = 0;
  pbl_test_assert_eq(pbl_rproc_boot(&s_rproc), 0);
  pbl_test_assert_eq(s_starts, 2);
}

PBL_TEST(remoteproc, boot_overflow) {
  pbl_test_assert_eq(pbl_device_init(&s_rproc.dev), 0);
  s_rproc_rproc_state.power = UINT8_MAX;
  pbl_test_assert_eq(pbl_rproc_boot(&s_rproc), -EOVERFLOW);
  pbl_test_assert_eq(s_rproc_rproc_state.power, UINT8_MAX);
  pbl_test_assert_eq(s_starts, 0);
}

PBL_TEST(remoteproc, boot_not_ready) {
  pbl_test_assert_eq(pbl_rproc_boot(&s_rproc), -ENODEV);
  pbl_test_assert_eq(s_starts, 0);
}

PBL_TEST(remoteproc, auto_boot_counts_as_one_user) {
  pbl_test_assert_eq(pbl_rproc_auto_boot(&s_auto), 0);
  pbl_test_assert(pbl_rproc_is_running(&s_auto));
  pbl_test_assert_eq(pbl_device_init(&s_auto.dev), 0);

  pbl_test_assert_eq(pbl_rproc_boot(&s_auto), 0);
  pbl_test_assert_eq(s_starts, 1);
  pbl_rproc_shutdown(&s_auto);
  pbl_test_assert_eq(s_stops, 0);
  pbl_rproc_shutdown(&s_auto);
  pbl_test_assert_eq(s_stops, 1);
}

PBL_TEST(remoteproc, auto_boot_failure) {
  s_start_ret = -EIO;
  pbl_test_assert_eq(pbl_rproc_auto_boot(&s_auto), -EIO);
  pbl_test_assert(!pbl_rproc_is_running(&s_auto));
}
