/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/flash/driver.h>
#include <pbl/util/size.h>

#include <fake_work.h>
#include <pbl_test.h>

#define SECTOR_SIZE    0x10000U
#define SUBSECTOR_SIZE 0x1000U

struct erase_cmd {
  uint32_t addr;
  uint32_t size;
};

static struct erase_cmd s_erases[64];
static int s_num_erases;
static bool s_blank;
static int s_erase_status;
static int s_erase_errors;
static int s_erase_busy_polls;
static int s_suspends;
static int s_resumes;
static int s_writes;
static int s_power_downs;
static int s_pm_suspends;
static int s_pm_resumes;
static int s_erase_ret;
static int s_status_calls;
static int s_read_ret;
static int s_write_ret;
static int s_suspend_ret;
static int s_resume_ret;

static int prv_read(const struct pbl_flash *flash, uint32_t addr, void *buf, size_t len) {
  memset(buf, s_blank ? 0xFF : 0x00, len);
  return s_read_ret;
}

static int prv_write(const struct pbl_flash *flash, uint32_t addr, const void *buf, size_t len) {
  s_writes++;
  return s_write_ret;
}

static int prv_erase(const struct pbl_flash *flash, uint32_t addr, uint32_t size) {
  pbl_test_assert(s_num_erases < (int)PBL_ARRAY_SIZE(s_erases));
  s_erases[s_num_erases++] = (struct erase_cmd){.addr = addr, .size = size};
  return s_erase_ret;
}

static int prv_erase_status(const struct pbl_flash *flash) {
  s_status_calls++;
  if (s_erase_errors > 0) {
    s_erase_errors--;
    return -EIO;
  }
  if (s_erase_busy_polls > 0) {
    s_erase_busy_polls--;
    return -EBUSY;
  }
  return s_erase_status;
}

static int prv_erase_suspend(const struct pbl_flash *flash) {
  s_suspends++;
  return s_suspend_ret;
}

static int prv_erase_resume(const struct pbl_flash *flash) {
  s_resumes++;
  return s_resume_ret;
}

static const struct pbl_flash_ops s_sync_ops = {
  .read = prv_read,
  .write = prv_write,
  .erase = prv_erase,
};

static int s_fn_calls;
static int s_stops;

static void prv_power_down(const struct pbl_flash *flash, pbl_flash_pm_fn_t fn, void *arg) {
  s_power_downs++;
  fn(arg);
}

static int prv_pm_suspend(const struct pbl_flash *flash) {
  s_pm_suspends++;
  return 0;
}

static void prv_pm_resume(const struct pbl_flash *flash) {
  s_pm_resumes++;
}

static void prv_stop(const struct pbl_flash *flash) {
  s_stops++;
}

static void prv_fn(void *arg) {
  s_fn_calls++;
}

static const struct pbl_flash_ops s_async_ops = {
  .read = prv_read,
  .write = prv_write,
  .erase = prv_erase,
  .erase_status = prv_erase_status,
  .erase_suspend = prv_erase_suspend,
  .erase_resume = prv_erase_resume,
  .power_down = prv_power_down,
  .pm_suspend = prv_pm_suspend,
  .pm_resume = prv_pm_resume,
  .stop = prv_stop,
};

static const struct pbl_flash_geometry s_geometry = {
  .size = 0x100000U,
  .page_size = 256U,
  .sector_size = SECTOR_SIZE,
  .subsector_size = SUBSECTOR_SIZE,
  .sector_erase_ms = 100U,
  .subsector_erase_ms = 100U,
};

PBL_FLASH_STATE_DEFINE(s_sync);
static const struct pbl_flash s_sync =
    PBL_FLASH_INIT(s_sync, "sync", nullptr, &s_sync_ops, &s_geometry, nullptr, nullptr);
PBL_DEVICE_REGISTER(s_sync, &s_sync.dev);

PBL_FLASH_STATE_DEFINE(s_async);
static const struct pbl_flash s_async =
    PBL_FLASH_INIT(s_async, "async", nullptr, &s_async_ops, &s_geometry, nullptr, nullptr);
PBL_DEVICE_REGISTER(s_async, &s_async.dev);

static int s_cb_status;
static int s_cb_calls;
static void *s_cb_arg;

static void prv_cb(int status, void *arg) {
  s_cb_status = status;
  s_cb_arg = arg;
  s_cb_calls++;
}

static void prv_fire_timers(int max) {
  for (int i = 0; i < max; i++) {
    struct pbl_delayed_work *timer = fake_work_get_next();
    if (timer == nullptr) {
      return;
    }
    fake_work_fire(timer);
  }
}

PBL_TEST_SETUP(flash_api) {
  s_sync_device_state = (struct pbl_device_state){};
  s_async_device_state = (struct pbl_device_state){};
  s_sync_flash_state = (struct pbl_flash_state){};
  s_async_flash_state = (struct pbl_flash_state){};

  s_num_erases = 0;
  s_blank = false;
  s_erase_status = 0;
  s_erase_errors = 0;
  s_erase_busy_polls = 0;
  s_suspends = 0;
  s_resumes = 0;
  s_writes = 0;
  s_power_downs = 0;
  s_pm_suspends = 0;
  s_pm_resumes = 0;
  s_fn_calls = 0;
  s_stops = 0;
  s_erase_ret = 0;
  s_status_calls = 0;
  s_read_ret = 0;
  s_write_ret = 0;
  s_suspend_ret = 0;
  s_resume_ret = 0;
  s_cb_status = 1;
  s_cb_calls = 0;
  s_cb_arg = nullptr;

  pbl_test_assert_eq(pbl_device_init(&s_sync.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_async.dev), 0);
}

PBL_TEST_TEARDOWN(flash_api) {
  fake_work_cleanup();
}

PBL_TEST(flash_api, erase_subsector) {
  pbl_test_assert_eq(pbl_flash_erase(&s_sync, 0x3000U, SUBSECTOR_SIZE), 0);
  pbl_test_assert_eq(s_num_erases, 1);
  pbl_test_assert_eq(s_erases[0].addr, 0x3000U);
  pbl_test_assert_eq(s_erases[0].size, SUBSECTOR_SIZE);
}

PBL_TEST(flash_api, erase_sector) {
  pbl_test_assert_eq(pbl_flash_erase(&s_sync, SECTOR_SIZE, SECTOR_SIZE), 0);
  pbl_test_assert_eq(s_num_erases, 1);
  pbl_test_assert_eq(s_erases[0].addr, SECTOR_SIZE);
  pbl_test_assert_eq(s_erases[0].size, SECTOR_SIZE);
}

PBL_TEST(flash_api, erase_rounds_length_up) {
  pbl_test_assert_eq(pbl_flash_erase(&s_sync, 0U, 1U), 0);
  pbl_test_assert_eq(s_num_erases, 1);
  pbl_test_assert_eq(s_erases[0].size, SUBSECTOR_SIZE);
}

PBL_TEST(flash_api, erase_uses_sectors_where_possible) {
  // 2 leading subsectors, 2 sectors, 1 trailing subsector
  pbl_test_assert_eq(pbl_flash_erase(&s_sync, 0xE000U, 0x31000U - 0xE000U), 0);
  pbl_test_assert_eq(s_num_erases, 5);
  pbl_test_assert_eq(s_erases[0].addr, 0xE000U);
  pbl_test_assert_eq(s_erases[0].size, SUBSECTOR_SIZE);
  pbl_test_assert_eq(s_erases[1].addr, 0xF000U);
  pbl_test_assert_eq(s_erases[1].size, SUBSECTOR_SIZE);
  pbl_test_assert_eq(s_erases[2].addr, 0x10000U);
  pbl_test_assert_eq(s_erases[2].size, SECTOR_SIZE);
  pbl_test_assert_eq(s_erases[3].addr, 0x20000U);
  pbl_test_assert_eq(s_erases[3].size, SECTOR_SIZE);
  pbl_test_assert_eq(s_erases[4].addr, 0x30000U);
  pbl_test_assert_eq(s_erases[4].size, SUBSECTOR_SIZE);
}

PBL_TEST(flash_api, erase_only_subsectors_when_no_sector_fits) {
  pbl_test_assert_eq(pbl_flash_erase(&s_sync, 0x1000U, 0x3000U), 0);
  pbl_test_assert_eq(s_num_erases, 3);
  for (int i = 0; i < 3; i++) {
    pbl_test_assert_eq(s_erases[i].addr, 0x1000U + i * SUBSECTOR_SIZE);
    pbl_test_assert_eq(s_erases[i].size, SUBSECTOR_SIZE);
  }
}

PBL_TEST(flash_api, erase_skips_blank_units) {
  s_blank = true;
  pbl_test_assert_eq(pbl_flash_erase(&s_sync, 0U, 2U * SECTOR_SIZE), 0);
  pbl_test_assert_eq(s_num_erases, 0);
}

PBL_TEST(flash_api, erase_rejects_bad_ranges) {
  pbl_test_assert_eq(pbl_flash_erase(&s_sync, 0x800U, SUBSECTOR_SIZE), -EINVAL);
  pbl_test_assert_eq(pbl_flash_erase(&s_sync, 0U - SUBSECTOR_SIZE, SUBSECTOR_SIZE), -EINVAL);
  pbl_test_assert_eq(pbl_flash_erase(&s_sync, s_geometry.size, SUBSECTOR_SIZE), -EINVAL);
  pbl_test_assert_eq(s_num_erases, 0);
}

PBL_TEST(flash_api, access_out_of_range) {
  uint8_t buf[4];

  pbl_test_assert_eq(pbl_flash_read(&s_sync, s_geometry.size - 2U, buf, sizeof(buf)), -EINVAL);
  pbl_test_assert_eq(pbl_flash_write(&s_sync, 0U - 1U, buf, sizeof(buf)), -EINVAL);
  pbl_test_assert_eq(s_writes, 0);
}

PBL_TEST(flash_api, erase_async_completes_through_callback) {
  pbl_test_assert_eq(pbl_flash_erase_async(&s_sync, 0U, 2U * SECTOR_SIZE, prv_cb, (void *)0x1234),
                     0);
  prv_fire_timers(10);
  pbl_test_assert_eq(s_num_erases, 2);
  pbl_test_assert_eq(s_cb_calls, 1);
  pbl_test_assert_eq(s_cb_status, 0);
  pbl_test_assert_ptr_eq(s_cb_arg, (void *)0x1234);
}

PBL_TEST(flash_api, erase_async_empty_range) {
  pbl_test_assert_eq(pbl_flash_erase_async(&s_sync, 0U, 0U, prv_cb, nullptr), 0);
  pbl_test_assert_eq(s_cb_calls, 1);
  pbl_test_assert_eq(s_cb_status, 0);
  pbl_test_assert_eq(s_num_erases, 0);
}

PBL_TEST(flash_api, async_driver_polls_status) {
  s_erase_status = -EBUSY;

  pbl_test_assert_eq(pbl_flash_erase_async(&s_async, SECTOR_SIZE, SECTOR_SIZE, prv_cb, nullptr), 0);
  pbl_test_assert_eq(s_num_erases, 1);
  pbl_test_assert_eq(s_cb_calls, 0);

  prv_fire_timers(3);
  pbl_test_assert_eq(s_cb_calls, 0);

  s_erase_status = 0;
  prv_fire_timers(1);
  pbl_test_assert_eq(s_cb_calls, 1);
  pbl_test_assert_eq(s_cb_status, 0);
}

PBL_TEST(flash_api, erase_retried_on_error) {
  s_erase_errors = 1;

  pbl_test_assert_eq(pbl_flash_erase(&s_async, SECTOR_SIZE, SECTOR_SIZE), 0);
  pbl_test_assert_eq(s_num_erases, 2);
  pbl_test_assert_eq(s_erases[1].addr, SECTOR_SIZE);
}

PBL_TEST(flash_api, erase_gives_up_after_retries) {
  s_erase_errors = 100;

  pbl_test_assert_eq(pbl_flash_erase_async(&s_async, SECTOR_SIZE, SECTOR_SIZE, prv_cb, nullptr), 0);
  prv_fire_timers(20);
  pbl_test_assert_eq(s_cb_calls, 1);
  pbl_test_assert_eq(s_cb_status, -EIO);
  // The first attempt and three retries
  pbl_test_assert_eq(s_num_erases, 4);
}

PBL_TEST(flash_api, read_suspends_and_resumes_erase) {
  uint8_t buf[4];

  s_erase_status = -EBUSY;

  pbl_test_assert_eq(pbl_flash_erase_async(&s_async, SECTOR_SIZE, SECTOR_SIZE, prv_cb, nullptr), 0);

  pbl_test_assert_eq(pbl_flash_read(&s_async, 0U, buf, sizeof(buf)), 0);
  pbl_test_assert_eq(s_suspends, 1);
  pbl_test_assert_eq(s_resumes, 0);
  pbl_test_assert(fake_work_is_scheduled(&s_async_flash_state.resume_timer));

  // Further reads while suspended do not suspend again
  pbl_test_assert_eq(pbl_flash_read(&s_async, 0U, buf, sizeof(buf)), 0);
  pbl_test_assert_eq(s_suspends, 1);

  fake_work_fire(&s_async_flash_state.resume_timer);
  pbl_test_assert_eq(s_resumes, 1);
}

PBL_TEST(flash_api, is_erased) {
  pbl_test_assert(!pbl_flash_is_erased(&s_sync, 0U, SUBSECTOR_SIZE));
  s_blank = true;
  pbl_test_assert(pbl_flash_is_erased(&s_sync, 0U, SUBSECTOR_SIZE));
}

PBL_TEST(flash_api, protected_range) {
  uint8_t buf[4] = {};

  pbl_test_assert_eq(pbl_flash_protect(&s_sync, SECTOR_SIZE, SECTOR_SIZE), 0);

  pbl_test_assert_eq(pbl_flash_erase_async(&s_sync, SECTOR_SIZE, SECTOR_SIZE, prv_cb, nullptr),
                     -EACCES);
  pbl_test_assert_eq(pbl_flash_erase(&s_sync, 0U, 2U * SECTOR_SIZE), -EACCES);
  pbl_test_assert_eq(pbl_flash_write(&s_sync, SECTOR_SIZE - 2U, buf, sizeof(buf)), -EACCES);
  pbl_test_assert_eq(s_num_erases, 0);
  pbl_test_assert_eq(s_writes, 0);

  pbl_test_assert_eq(pbl_flash_unprotect(&s_sync), 0);
  pbl_test_assert_eq(pbl_flash_erase(&s_sync, SECTOR_SIZE, SECTOR_SIZE), 0);
  pbl_test_assert_eq(pbl_flash_write(&s_sync, SECTOR_SIZE, buf, sizeof(buf)), 0);
  pbl_test_assert_eq(s_num_erases, 1);
  pbl_test_assert_eq(s_writes, 1);
}

PBL_TEST(flash_api, locked_range) {
  uint8_t buf[4] = {};

  pbl_test_assert_eq(pbl_flash_lock_range(&s_sync, SECTOR_SIZE, 0U), -EINVAL);
  pbl_test_assert_eq(pbl_flash_lock_range(&s_sync, SECTOR_SIZE, SECTOR_SIZE), 0);
  pbl_test_assert_eq(pbl_flash_lock_range(&s_sync, 0U, SECTOR_SIZE), -EBUSY);

  // Permanent lock is not cleared by pbl_flash_unprotect()
  pbl_test_assert_eq(pbl_flash_unprotect(&s_sync), 0);
  pbl_test_assert_eq(pbl_flash_erase(&s_sync, SECTOR_SIZE, SECTOR_SIZE), -EACCES);
  pbl_test_assert_eq(pbl_flash_write(&s_sync, SECTOR_SIZE, buf, sizeof(buf)), -EACCES);
  pbl_test_assert_eq(s_num_erases, 0);
  pbl_test_assert_eq(s_writes, 0);

  // Unlocked regions remain writable
  pbl_test_assert_eq(pbl_flash_write(&s_sync, 0U, buf, sizeof(buf)), 0);
  pbl_test_assert_eq(s_writes, 1);
}

PBL_TEST(flash_api, not_ready) {
  uint8_t buf[4];

  s_sync_device_state = (struct pbl_device_state){};

  pbl_test_assert_eq(pbl_flash_read(&s_sync, 0U, buf, sizeof(buf)), -ENODEV);
  pbl_test_assert_eq(pbl_flash_erase(&s_sync, 0U, SUBSECTOR_SIZE), -ENODEV);
}

PBL_TEST(flash_api, coredump_mode_is_synchronous) {
  pbl_test_assert_eq(pbl_flash_coredump_init(&s_async), 0);

  pbl_test_assert_eq(pbl_flash_erase(&s_async, 0U, SECTOR_SIZE + SUBSECTOR_SIZE), 0);
  pbl_test_assert_eq(s_num_erases, 2);
  pbl_test_assert_eq(s_erases[0].size, SECTOR_SIZE);
  pbl_test_assert_eq(s_erases[1].size, SUBSECTOR_SIZE);
  pbl_test_assert_eq(s_suspends, 0);
  pbl_test_assert_eq(pbl_flash_erase_async(&s_async, 0U, SUBSECTOR_SIZE, prv_cb, nullptr), -EPERM);
}

PBL_TEST(flash_api, stays_powered_during_erase) {
  s_erase_status = -EBUSY;

  pbl_test_assert_eq(pbl_flash_erase_async(&s_async, SECTOR_SIZE, SECTOR_SIZE, prv_cb, nullptr), 0);
  pbl_flash_power_down(&s_async, prv_fn, nullptr);
  pbl_test_assert_eq(s_power_downs, 0);
  pbl_test_assert_eq(s_fn_calls, 1);

  s_erase_status = 0;
  prv_fire_timers(1);
  pbl_test_assert_eq(s_cb_calls, 1);

  pbl_flash_power_down(&s_async, prv_fn, nullptr);
  pbl_test_assert_eq(s_power_downs, 1);
  pbl_test_assert_eq(s_fn_calls, 2);
}

PBL_TEST(flash_api, stays_powered_up_during_erase) {
  s_erase_status = -EBUSY;

  pbl_test_assert_eq(pbl_flash_erase_async(&s_async, SECTOR_SIZE, SECTOR_SIZE, prv_cb, nullptr), 0);
  pbl_test_assert_eq(pbl_flash_pm_suspend(&s_async), -EBUSY);
  pbl_test_assert_eq(s_pm_suspends, 0);

  s_erase_status = 0;
  prv_fire_timers(1);
  pbl_test_assert_eq(s_cb_calls, 1);

  pbl_test_assert_eq(pbl_flash_pm_suspend(&s_async), 0);
  pbl_flash_pm_resume(&s_async);
  pbl_test_assert_eq(s_pm_suspends, 1);
  pbl_test_assert_eq(s_pm_resumes, 1);
}

PBL_TEST(flash_api, suspend_needs_the_driver) {
  pbl_test_assert_eq(pbl_flash_pm_suspend(&s_sync), -ENOTSUP);
}

PBL_TEST(flash_api, stop_refuses_access) {
  uint8_t byte;

  pbl_flash_stop(&s_async);
  pbl_test_assert_eq(s_stops, 1);

  pbl_test_assert_eq(pbl_flash_read(&s_async, 0U, &byte, 1U), -ENODEV);
  pbl_test_assert_eq(pbl_flash_write(&s_async, 0U, &byte, 1U), -ENODEV);
  pbl_test_assert_eq(pbl_flash_erase(&s_async, 0U, SUBSECTOR_SIZE), -ENODEV);

  pbl_flash_stop(&s_async);
  pbl_test_assert_eq(s_stops, 1);

  pbl_test_assert_eq(pbl_flash_coredump_init(&s_async), 0);
  pbl_test_assert_eq(pbl_flash_read(&s_async, 0U, &byte, 1U), 0);
}

PBL_TEST(flash_api, erase_completed_by_driver) {
  s_erase_ret = 1;

  pbl_test_assert_eq(pbl_flash_erase(&s_async, 0U, SECTOR_SIZE + SUBSECTOR_SIZE), 0);
  pbl_test_assert_eq(s_num_erases, 2);
  pbl_test_assert_eq(s_status_calls, 0);
}

PBL_TEST(flash_api, read_and_write_errors_are_returned) {
  uint8_t buf[4] = {};

  s_read_ret = -EIO;
  s_write_ret = -ETIMEDOUT;

  pbl_test_assert_eq(pbl_flash_read(&s_sync, 0U, buf, sizeof(buf)), -EIO);
  pbl_test_assert_eq(pbl_flash_write(&s_sync, 0U, buf, sizeof(buf)), -ETIMEDOUT);
  pbl_test_assert_eq(s_writes, 1);
}

PBL_TEST(flash_api, unreadable_unit_is_erased) {
  s_blank = true;
  s_read_ret = -EIO;

  pbl_test_assert(!pbl_flash_is_erased(&s_sync, 0U, SUBSECTOR_SIZE));
  pbl_test_assert_eq(pbl_flash_erase(&s_sync, 0U, SUBSECTOR_SIZE), 0);
  pbl_test_assert_eq(s_num_erases, 1);
}

PBL_TEST(flash_api, failed_suspend_waits_for_erase) {
  uint8_t buf[4];

  s_erase_busy_polls = 3;
  s_suspend_ret = -EIO;

  pbl_test_assert_eq(pbl_flash_erase_async(&s_async, SECTOR_SIZE, SECTOR_SIZE, prv_cb, nullptr), 0);
  pbl_test_assert_eq(pbl_flash_read(&s_async, 0U, buf, sizeof(buf)), 0);
  pbl_test_assert_eq(s_suspends, 1);
  pbl_test_assert_eq(s_status_calls, 4);
  pbl_test_assert(!fake_work_is_scheduled(&s_async_flash_state.resume_timer));

  prv_fire_timers(1);
  pbl_test_assert_eq(s_cb_calls, 1);
  pbl_test_assert_eq(s_cb_status, 0);
  pbl_test_assert_eq(s_resumes, 0);
}

PBL_TEST(flash_api, failed_suspend_and_status_fail_access) {
  uint8_t buf[4] = {};

  s_suspend_ret = -EIO;

  pbl_test_assert_eq(pbl_flash_erase_async(&s_async, SECTOR_SIZE, SECTOR_SIZE, prv_cb, nullptr), 0);

  s_blank = true;
  s_erase_errors = 1;
  pbl_test_assert_eq(pbl_flash_read(&s_async, 0U, buf, sizeof(buf)), -EIO);
  s_erase_errors = 1;
  pbl_test_assert_eq(pbl_flash_write(&s_async, 0U, buf, sizeof(buf)), -EIO);
  s_erase_errors = 1;
  pbl_test_assert(!pbl_flash_is_erased(&s_async, 0U, SUBSECTOR_SIZE));
  pbl_test_assert_eq(s_writes, 0);
  pbl_test_assert(!fake_work_is_scheduled(&s_async_flash_state.resume_timer));

  prv_fire_timers(5);
  pbl_test_assert_eq(s_cb_calls, 1);
  pbl_test_assert_eq(s_cb_status, -EIO);
  pbl_test_assert_eq(s_num_erases, 1);
}

PBL_TEST(flash_api, failed_suspend_wait_is_bounded) {
  uint8_t buf[4];

  s_erase_status = -EBUSY;
  s_suspend_ret = -EIO;

  pbl_test_assert_eq(pbl_flash_erase_async(&s_async, SECTOR_SIZE, SECTOR_SIZE, prv_cb, nullptr), 0);
  pbl_test_assert_eq(pbl_flash_read(&s_async, 0U, buf, sizeof(buf)), -ETIMEDOUT);

  prv_fire_timers(5);
  pbl_test_assert_eq(s_cb_calls, 1);
  pbl_test_assert_eq(s_cb_status, -ETIMEDOUT);
  pbl_test_assert_eq(s_num_erases, 1);
}

PBL_TEST(flash_api, failed_resume_fails_erase) {
  uint8_t buf[4];

  s_erase_status = -EBUSY;
  s_resume_ret = -EIO;

  pbl_test_assert_eq(pbl_flash_erase_async(&s_async, SECTOR_SIZE, SECTOR_SIZE, prv_cb, nullptr), 0);
  pbl_test_assert_eq(pbl_flash_read(&s_async, 0U, buf, sizeof(buf)), 0);
  fake_work_fire(&s_async_flash_state.resume_timer);
  pbl_test_assert_eq(s_resumes, 1);

  prv_fire_timers(5);
  pbl_test_assert_eq(s_cb_calls, 1);
  pbl_test_assert_eq(s_cb_status, -EIO);
  pbl_test_assert_eq(s_num_erases, 1);
}
