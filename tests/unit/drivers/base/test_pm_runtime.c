/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/device.h>
#include <pbl/pm_runtime.h>
#include <pbl/util/misc.h>

#include <fake_pm_work.h>
#include <pbl_test.h>

struct test_dev {
  struct pbl_device dev;
  char tag;
};

// Callbacks, in order: upper case for a resume, lower case for a suspend
static char s_log[32];
static int s_resume_ret;
static int s_suspend_ret;

static void prv_log(const struct pbl_device *dev, bool resume) {
  const struct test_dev *td = PBL_CONTAINER_OF(dev, const struct test_dev, dev);
  size_t n = strlen(s_log);

  s_log[n] = resume ? td->tag : (char)(td->tag - 'A' + 'a');
  s_log[n + 1] = '\0';
}

static int prv_runtime_resume(const struct pbl_device *dev) {
  if (s_resume_ret != 0) {
    return s_resume_ret;
  }
  prv_log(dev, true);
  return 0;
}

static int prv_runtime_suspend(const struct pbl_device *dev) {
  if (s_suspend_ret != 0) {
    return s_suspend_ret;
  }
  prv_log(dev, false);
  return 0;
}

static const struct pbl_dev_pm_ops s_pm_ops = {
  .runtime_suspend = prv_runtime_suspend,
  .runtime_resume = prv_runtime_resume,
};

PBL_DEVICE_CLASS_PM_DEFINE(s_class, "test", &s_pm_ops);

static int prv_init(const struct pbl_device *dev) {
  pbl_pm_runtime_set_active(dev);
  pbl_pm_runtime_enable(dev);
  return 0;
}

#define TEST_DEV(sym, _tag, _parent)                                      \
  PBL_DEVICE_STATE_DEFINE(sym);                                           \
  static struct test_dev sym = {                                          \
    .dev = PBL_DEVICE_INIT_CLASS(sym, #sym, prv_init, _parent, &s_class), \
    .tag = _tag,                                                          \
  };                                                                      \
  PBL_DEVICE_REGISTER(sym, &sym.dev)

// A bus with two devices on it
TEST_DEV(s_bus, 'B', nullptr);
TEST_DEV(s_a, 'A', &s_bus.dev);
TEST_DEV(s_c, 'C', &s_bus.dev);

static enum pbl_rpm_status prv_status(const struct test_dev *td) {
  return pbl_pm_runtime_status(&td->dev);
}

PBL_TEST_SETUP(pm_runtime) {
  *s_bus.dev.state = (struct pbl_device_state){0};
  *s_a.dev.state = (struct pbl_device_state){0};
  *s_c.dev.state = (struct pbl_device_state){0};
  s_fake_pm_now = 0U;
  s_resume_ret = 0;
  s_suspend_ret = 0;

  pbl_test_assert_eq(pbl_device_init(&s_a.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_c.dev), 0);
  prv_fake_pm_reset();
  s_log[0] = '\0';
}

PBL_TEST(pm_runtime, idle_devices_are_suspended_once_initialized_children_first) {
  // Setup ran the queued work: the devices went down, the bus last
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_SUSPENDED);
  pbl_test_assert_eq(prv_status(&s_c), PBL_RPM_SUSPENDED);
  pbl_test_assert_eq(prv_status(&s_bus), PBL_RPM_SUSPENDED);
}

PBL_TEST(pm_runtime, resuming_a_device_resumes_its_parent_first) {
  pbl_test_assert_eq(pbl_pm_runtime_resume_and_get(&s_a.dev), 0);
  pbl_test_assert_str_eq(s_log, "BA");
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_ACTIVE);
  pbl_test_assert_eq(prv_status(&s_bus), PBL_RPM_ACTIVE);

  pbl_test_assert_eq(pbl_pm_runtime_resume_and_get(&s_a.dev), 0);
  pbl_test_assert_str_eq(s_log, "BA");
}

PBL_TEST(pm_runtime, the_last_put_suspends_from_the_work_queue) {
  pbl_test_assert_eq(pbl_pm_runtime_resume_and_get(&s_a.dev), 0);
  pbl_test_assert_eq(pbl_pm_runtime_resume_and_get(&s_a.dev), 0);

  pbl_pm_runtime_put(&s_a.dev);
  prv_fake_pm_run();
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_ACTIVE);

  pbl_pm_runtime_put(&s_a.dev);
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_ACTIVE);
  prv_fake_pm_run();
  pbl_test_assert_str_eq(s_log, "BAab");
  pbl_test_assert_eq(prv_status(&s_bus), PBL_RPM_SUSPENDED);
}

PBL_TEST(pm_runtime, a_parent_stays_up_while_a_child_is_active) {
  pbl_test_assert_eq(pbl_pm_runtime_resume_and_get(&s_a.dev), 0);
  pbl_test_assert_eq(pbl_pm_runtime_resume_and_get(&s_c.dev), 0);
  pbl_test_assert_str_eq(s_log, "BAC");

  pbl_pm_runtime_put(&s_a.dev);
  prv_fake_pm_run();
  pbl_test_assert_eq(prv_status(&s_bus), PBL_RPM_ACTIVE);

  pbl_pm_runtime_put(&s_c.dev);
  prv_fake_pm_run();
  pbl_test_assert_str_eq(s_log, "BACacb");
}

PBL_TEST(pm_runtime, put_sync_suspends_before_returning) {
  pbl_test_assert_eq(pbl_pm_runtime_resume_and_get(&s_a.dev), 0);
  pbl_test_assert_eq(pbl_pm_runtime_put_sync(&s_a.dev), 0);
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_SUSPENDED);

  // The parent follows from the work queue
  pbl_test_assert_eq(prv_status(&s_bus), PBL_RPM_ACTIVE);
  prv_fake_pm_run();
  pbl_test_assert_eq(prv_status(&s_bus), PBL_RPM_SUSPENDED);
}

PBL_TEST(pm_runtime, autosuspend_waits_for_the_device_to_stay_idle) {
  const pbl_tick_t delay = pbl_ms_to_ticks(100U);

  pbl_pm_runtime_set_autosuspend_delay(&s_a.dev, 100U);
  pbl_pm_runtime_use_autosuspend(&s_a.dev);

  pbl_test_assert_eq(pbl_pm_runtime_resume_and_get(&s_a.dev), 0);
  pbl_pm_runtime_put_autosuspend(&s_a.dev);
  prv_fake_pm_run();
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_ACTIVE);

  // Used again halfway through: the delay starts over
  prv_fake_pm_advance(delay / 2U);
  pbl_test_assert_eq(pbl_pm_runtime_resume_and_get(&s_a.dev), 0);
  pbl_pm_runtime_put_autosuspend(&s_a.dev);
  prv_fake_pm_run();

  prv_fake_pm_advance(delay / 2U);
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_ACTIVE);

  prv_fake_pm_advance(delay / 2U);
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_SUSPENDED);
  pbl_test_assert_eq(prv_status(&s_bus), PBL_RPM_SUSPENDED);
}

PBL_TEST(pm_runtime, a_failed_resume_takes_no_reference) {
  s_resume_ret = -EIO;
  pbl_test_assert_eq(pbl_pm_runtime_resume_and_get(&s_a.dev), -EIO);
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_SUSPENDED);

  s_resume_ret = 0;
  pbl_test_assert_eq(pbl_pm_runtime_resume_and_get(&s_a.dev), 0);
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_ACTIVE);
  pbl_pm_runtime_put(&s_a.dev);
  prv_fake_pm_run();
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_SUSPENDED);
}

PBL_TEST(pm_runtime, a_busy_device_stays_up) {
  pbl_test_assert_eq(pbl_pm_runtime_resume_and_get(&s_a.dev), 0);
  s_suspend_ret = -EBUSY;
  pbl_pm_runtime_put(&s_a.dev);
  prv_fake_pm_run();
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_ACTIVE);
  pbl_test_assert_eq(prv_status(&s_bus), PBL_RPM_ACTIVE);
}

PBL_TEST(pm_runtime, forbid_keeps_a_device_up_until_allowed) {
  pbl_pm_runtime_forbid(&s_a.dev);
  pbl_pm_runtime_forbid(&s_a.dev);
  prv_fake_pm_run();
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_ACTIVE);

  pbl_pm_runtime_allow(&s_a.dev);
  prv_fake_pm_run();
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_SUSPENDED);
}

PBL_TEST(pm_runtime, a_disabled_device_is_left_as_it_is) {
  pbl_pm_runtime_disable(&s_a.dev);
  pbl_test_assert_eq(pbl_pm_runtime_resume_and_get(&s_a.dev), -EACCES);
  pbl_test_assert_str_eq(s_log, "");

  pbl_pm_runtime_enable(&s_a.dev);
  pbl_test_assert_eq(pbl_pm_runtime_resume_and_get(&s_a.dev), 0);
  pbl_pm_runtime_disable(&s_a.dev);
  pbl_pm_runtime_put(&s_a.dev);
  prv_fake_pm_run();
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_ACTIVE);
}

PBL_TEST(pm_runtime, an_irq_safe_device_keeps_a_blocking_parent_up) {
  pbl_pm_runtime_irq_safe(&s_a.dev);
  pbl_test_assert_eq(prv_status(&s_bus), PBL_RPM_ACTIVE);

  pbl_test_assert_eq(pbl_pm_runtime_resume_and_get(&s_a.dev), 0);
  pbl_test_assert_eq(pbl_pm_runtime_put_sync(&s_a.dev), 0);
  prv_fake_pm_run();
  pbl_test_assert_eq(prv_status(&s_a), PBL_RPM_SUSPENDED);
  pbl_test_assert_eq(prv_status(&s_bus), PBL_RPM_ACTIVE);
}
