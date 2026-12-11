/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/kernel/work.h>
#include <pbl/shell/backend.h>
#include <pbl/shell/shell.h>
#include <pbl/util/size.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/app_manager.h>

DEFINE_FFF_GLOBALS;

FAKE_VALUE_FUNC(int, app_db_delete, const uint8_t *, int);
FAKE_VOID_FUNC(app_manager_put_launch_app_event, const AppLaunchEventConfig *);

// The firmware's command root.
PBL_SHELL_SUBCMD_SET_CREATE(sub_pebble);
PBL_SHELL_CMD_REGISTER(pebble, sub_pebble, "Firmware", nullptr);

bool pbl_sys_work_call(pbl_work_call_fn_t fn, void *data) {
  fn(data);
  return true;
}

bool pbl_sys_work_call_from_isr(pbl_work_call_fn_t fn, void *data) {
  return pbl_sys_work_call(fn, data);
}

static char s_out[1024];
static size_t s_out_len;
static int s_done_ret;

static void prv_write(const struct pbl_shell *sh, const char *data, size_t len) {
  pbl_test_assert_lt(s_out_len + len, sizeof(s_out));
  memcpy(&s_out[s_out_len], data, len);
  s_out_len += len;
  s_out[s_out_len] = '\0';
}

static void prv_done(const struct pbl_shell *sh, int ret) {
  s_done_ret = ret;
}

static const struct pbl_shell_backend_api s_api = {
  .write = prv_write,
  .done = prv_done,
};

PBL_SHELL_DEFINE(test_sh, nullptr, &s_api, nullptr);

static int prv_exec(const char *line) {
  s_out_len = 0;
  s_out[0] = '\0';
  s_done_ret = 1;
  pbl_test_assert_eq(pbl_shell_execute_line(&test_sh, line, strlen(line)), 0);
  return s_done_ret;
}

// Installed apps: system ones have negative IDs.
static const AppInstallEntry s_entries[] = {
  {.install_id = -3, .name = "Settings", .uuid = {0x01}},
  {.install_id = 5, .name = "Weather", .uuid = {0xab, 0xcd}},
  {.install_id = 6, .name = "Steps", .uuid = {0x12}, .has_worker = true},
};

static const AppInstallEntry *prv_find(AppInstallId id) {
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_entries); i++) {
    if (s_entries[i].install_id == id) {
      return &s_entries[i];
    }
  }
  return nullptr;
}

bool app_install_get_entry_for_install_id(AppInstallId id, AppInstallEntry *entry) {
  const AppInstallEntry *found = prv_find(id);
  if (found) {
    *entry = *found;
  }
  return found != nullptr;
}

bool app_install_entry_has_worker(const AppInstallEntry *entry) {
  return entry->has_worker;
}

bool app_install_id_from_system(AppInstallId id) {
  return id < 0;
}

void app_install_enumerate_entries(AppInstallEnumerateCb cb, void *data) {
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_entries); i++) {
    AppInstallEntry entry = s_entries[i];
    if (!cb(&entry, data)) {
      break;
    }
  }
}

static AppInstallId s_launched_id;

static void prv_capture_launch(const AppLaunchEventConfig *config) {
  s_launched_id = config->id;
}

static Uuid s_deleted_uuid;

static int prv_capture_delete(const uint8_t *key, int key_len) {
  pbl_test_assert_eq(key_len, sizeof(Uuid));
  memcpy(&s_deleted_uuid, key, sizeof(Uuid));
  return 0;
}

PBL_TEST_SETUP(process_commands) {
  RESET_FAKE(app_db_delete);
  RESET_FAKE(app_manager_put_launch_app_event);
  FFF_RESET_HISTORY();
  app_manager_put_launch_app_event_fake.custom_fake = prv_capture_launch;
  app_db_delete_fake.custom_fake = prv_capture_delete;
  memset(test_sh.ctx, 0, sizeof(*test_sh.ctx));
  s_launched_id = 0;
}

PBL_TEST(process_commands, list_skips_system_apps) {
  pbl_test_assert_eq(prv_exec("pebble app list"), 0);
  pbl_test_assert(strstr(s_out, "5: Weather {abcd0000-0000-0000-0000-000000000000}"));
  pbl_test_assert(strstr(s_out, "6: Steps"));
  pbl_test_assert(!strstr(s_out, "Settings"));
}

PBL_TEST(process_commands, launch) {
  pbl_test_assert_eq(prv_exec("pebble app launch 5"), 0);
  pbl_test_assert_eq(s_launched_id, 5);
  pbl_test_assert(strstr(s_out, "OK"));

  pbl_test_assert_eq(prv_exec("pebble app launch 9"), -ENOENT);
  pbl_test_assert_eq(prv_exec("pebble app launch 0"), -EINVAL);
  pbl_test_assert_eq(prv_exec("pebble app launch five"), -EINVAL);
  pbl_test_assert_eq(app_manager_put_launch_app_event_fake.call_count, 1);
}

PBL_TEST(process_commands, remove) {
  pbl_test_assert_eq(prv_exec("pebble app remove 5"), 0);
  pbl_test_assert(uuid_equal(&s_deleted_uuid, &s_entries[1].uuid));

  pbl_test_assert_eq(prv_exec("pebble app remove 7"), -ENOENT);
  pbl_test_assert_eq(prv_exec("pebble app remove x"), -EINVAL);
  pbl_test_assert_eq(app_db_delete_fake.call_count, 1);
}

PBL_TEST(process_commands, worker_launch) {
  pbl_test_assert_eq(prv_exec("pebble worker launch 6"), 0);
  pbl_test_assert_eq(s_launched_id, 6);

  // An app without a worker, or no app at all.
  pbl_test_assert_eq(prv_exec("pebble worker launch 5"), -ENOENT);
  pbl_test_assert_eq(prv_exec("pebble worker launch 8"), -ENOENT);
  pbl_test_assert_eq(prv_exec("pebble worker launch -"), -EINVAL);
  pbl_test_assert_eq(app_manager_put_launch_app_event_fake.call_count, 1);
}
