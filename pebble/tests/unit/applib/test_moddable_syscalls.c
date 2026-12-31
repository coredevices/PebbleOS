/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_app_manager.h"
#include "fake_pebble_tasks.h"
#include "stubs_kernel_syscall.h"

#include <errno.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>
#include <pbl/settings/settings.h>
#include <pbl/util/size.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/applib/moddable/moddable_private.h>
#include <pebble/applib/moddable/moddable_syscalls.h>
#include <pebble/core/event_loop.h>
#include <pebble/ui/dialogs/expandable_dialog.h>

DEFINE_FFF_GLOBALS;

#define APP_ID 5
#define UUID   "{f9c6ebe4-06cd-46f1-b151-240874d20773}"

FAKE_VALUE_FUNC(int, pbl_fs_open, struct pbl_fs_file *, const char *, uint32_t);
FAKE_VALUE_FUNC(ssize_t, pbl_fs_read, struct pbl_fs_file *, void *, size_t);
FAKE_VALUE_FUNC(ssize_t, pbl_fs_write, struct pbl_fs_file *, const void *, size_t);
FAKE_VALUE_FUNC(off_t, pbl_fs_seek, struct pbl_fs_file *, off_t, int);
FAKE_VALUE_FUNC(off_t, pbl_fs_size, struct pbl_fs_file *);
FAKE_VALUE_FUNC(int, pbl_fs_truncate, struct pbl_fs_file *, off_t);
FAKE_VALUE_FUNC(int, pbl_fs_close, struct pbl_fs_file *);
FAKE_VALUE_FUNC(int, pbl_fs_discard, struct pbl_fs_file *);
FAKE_VALUE_FUNC(int, pbl_fs_unlink, const char *);
FAKE_VALUE_FUNC(int, pbl_fs_stat, const char *, struct pbl_fs_dirent *);
FAKE_VALUE_FUNC(int, pbl_fs_opendir, struct pbl_fs_dir *, const char *);
FAKE_VALUE_FUNC(int, pbl_fs_readdir, struct pbl_fs_dir *, struct pbl_fs_dirent *);
FAKE_VALUE_FUNC(int, pbl_fs_closedir, struct pbl_fs_dir *);
FAKE_VALUE_FUNC(int, pbl_fs_pfs_optimal_size, const char *, int);

FAKE_VALUE_FUNC(int, pbl_settings_open, struct pbl_settings_file *, const char *, int);
FAKE_VOID_FUNC(pbl_settings_close, struct pbl_settings_file *);
FAKE_VALUE_FUNC(size_t, pbl_settings_get_len, struct pbl_settings_file *, const void *, size_t);
FAKE_VALUE_FUNC(int, pbl_settings_get, struct pbl_settings_file *, const void *, size_t, void *,
                size_t);
FAKE_VALUE_FUNC(int, pbl_settings_set, struct pbl_settings_file *, const void *, size_t,
                const void *, size_t);
FAKE_VALUE_FUNC(int, pbl_settings_delete, struct pbl_settings_file *, const void *, size_t);
FAKE_VALUE_FUNC(int, pbl_settings_each, struct pbl_settings_file *, pbl_settings_each_cb_t, void *);
FAKE_VOID_FUNC(pbl_settings_read_key, struct pbl_settings_file *, void *, size_t);

FAKE_VALUE_FUNC(struct pbl_pp_session *, pbl_pp_session_get_system);
FAKE_VALUE_FUNC(size_t, pbl_pp_send_buffer_max_payload, const struct pbl_pp_session *);
FAKE_VALUE_FUNC(struct pbl_pp_send_buffer *, pbl_pp_send_buffer_begin, struct pbl_pp_session *,
                uint16_t, size_t, uint32_t);
FAKE_VALUE_FUNC(bool, pbl_pp_send_buffer_write, struct pbl_pp_send_buffer *, const uint8_t *,
                size_t);
FAKE_VOID_FUNC(pbl_pp_send_buffer_end, struct pbl_pp_send_buffer *);

FAKE_VALUE_FUNC(bool, app_log_is_bt_enabled);
FAKE_VALUE_FUNC(bool, app_manager_is_watchface_running);
FAKE_VOID_FUNC(main_work_call, pbl_work_call_fn_t, void *);
FAKE_VOID_FUNC(watchface_set_default_install_id, AppInstallId);
FAKE_VOID_FUNC(watchface_launch_default, const AnimationImplementation *);

FAKE_VOID_FUNC(expandable_dialog_set_header, ExpandableDialog *, const char *);
FAKE_VALUE_FUNC(const char *, process_metadata_get_name, const PebbleProcessMd *);

#define FAKES(FAKE)                      \
  FAKE(pbl_fs_open)                      \
  FAKE(pbl_fs_read)                      \
  FAKE(pbl_fs_write)                     \
  FAKE(pbl_fs_seek)                      \
  FAKE(pbl_fs_size)                      \
  FAKE(pbl_fs_truncate)                  \
  FAKE(pbl_fs_close)                     \
  FAKE(pbl_fs_discard)                   \
  FAKE(pbl_fs_unlink)                    \
  FAKE(pbl_fs_stat)                      \
  FAKE(pbl_fs_opendir)                   \
  FAKE(pbl_fs_readdir)                   \
  FAKE(pbl_fs_closedir)                  \
  FAKE(pbl_fs_pfs_optimal_size)          \
  FAKE(pbl_settings_open)                \
  FAKE(pbl_settings_close)               \
  FAKE(pbl_settings_get_len)             \
  FAKE(pbl_settings_get)                 \
  FAKE(pbl_settings_set)                 \
  FAKE(pbl_settings_delete)              \
  FAKE(pbl_settings_each)                \
  FAKE(pbl_settings_read_key)            \
  FAKE(pbl_pp_session_get_system)        \
  FAKE(pbl_pp_send_buffer_max_payload)   \
  FAKE(pbl_pp_send_buffer_begin)         \
  FAKE(pbl_pp_send_buffer_write)         \
  FAKE(pbl_pp_send_buffer_end)           \
  FAKE(expandable_dialog_set_header)     \
  FAKE(process_metadata_get_name)        \
  FAKE(app_log_is_bt_enabled)            \
  FAKE(app_manager_is_watchface_running) \
  FAKE(main_work_call)                   \
  FAKE(watchface_set_default_install_id) \
  FAKE(watchface_launch_default)

bool arch_syscall_returns_to_user(void *ret_addr) {
  return true;
}

// Paths given to the kernel last, copied while the call lasts
static char s_path[PBL_FS_NAME_MAX + 2];

static int prv_open(struct pbl_fs_file *file, const char *path, uint32_t flags) {
  strncpy(s_path, path, sizeof(s_path) - 1);
  return pbl_fs_open_fake.return_val;
}

static int prv_settings_open(struct pbl_settings_file *file, const char *path, int max_size) {
  strncpy(s_path, path, sizeof(s_path) - 1);
  return pbl_settings_open_fake.return_val;
}

static const char *const NO_NAMES[] = {nullptr};
static const char *const *s_names;

static int prv_readdir(struct pbl_fs_dir *dir, struct pbl_fs_dirent *entry) {
  entry->name[0] = '\0';
  if (*s_names != nullptr) {
    strcpy(entry->name, *s_names++);
  }
  return 0;
}

static void prv_main_work_call(pbl_work_call_fn_t callback, void *data) {
  callback(data);
}

PBL_TEST_SETUP(moddable_syscalls) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  stubs_syscall_init();
  stub_pebble_tasks_set_current(PebbleTask_App);
  stub_app_init();
  stub_app_set_install_id(APP_ID);
  s_app_md.common.is_moddable_app = true;
  memset(s_path, 0, sizeof(s_path));
  pbl_fs_open_fake.custom_fake = prv_open;
  s_names = NO_NAMES;
  pbl_fs_readdir_fake.custom_fake = prv_readdir;
  pbl_settings_open_fake.custom_fake = prv_settings_open;
  main_work_call_fake.custom_fake = prv_main_work_call;
}

PBL_TEST_TEARDOWN(moddable_syscalls) {
  moddable_app_cleanup();
}

PBL_TEST(moddable_syscalls, only_for_moddable_apps) {
  char name[8];
  s_app_md.common.is_moddable_app = false;
  pbl_test_assert_panic(sys_moddable_file_open("a", PBL_FS_O_READ));
  assert_syscall_failed();
  pbl_test_assert_eq(pbl_fs_open_fake.call_count, 0);

  stubs_syscall_init();
  s_app_md.common.is_moddable_app = true;
  stub_pebble_tasks_set_current(PebbleTask_Worker);
  pbl_test_assert_panic(sys_moddable_get_app_name(name, sizeof(name)));
  assert_syscall_failed();
}

PBL_TEST(moddable_syscalls, file_in_app_directory) {
  const int handle = sys_moddable_file_open("dir/name", PBL_FS_O_READ);
  pbl_test_assert_gt(handle, 0);
  pbl_test_assert_str_eq(s_path, "/@00000005/xs/dir/name");
  pbl_test_assert_eq(sys_moddable_file_close(handle), 0);
  pbl_test_assert_eq(sys_moddable_file_close(handle), -EBADF);
}

PBL_TEST(moddable_syscalls, file_outside_app_directory) {
  static const char *const PATHS[] = {"",      "/a",           ".",      "..",        "../a",
                                      "a/..",  "./a",          "a/./b",  "a/../../b", "\\a",
                                      "..\\a", "a\\..\\..\\b", "a/..\\b"};
  for (size_t i = 0; i < PBL_ARRAY_SIZE(PATHS); i++) {
    pbl_test_assert_eq(sys_moddable_file_open(PATHS[i], PBL_FS_O_READ), -EINVAL);
    pbl_test_assert_eq(sys_moddable_file_unlink(PATHS[i]), -EINVAL);
    pbl_test_assert_eq(sys_moddable_file_stat(PATHS[i]), -EINVAL);
  }
  pbl_test_assert_eq(pbl_fs_open_fake.call_count, 0);
  pbl_test_assert_eq(pbl_fs_stat_fake.call_count, 0);
  pbl_test_assert_gt(sys_moddable_file_open("..a", PBL_FS_O_READ), 0);
}

PBL_TEST(moddable_syscalls, file_name_length) {
  char path[MODDABLE_FILE_PATH_MAX_LEN + 2];
  memset(path, 'a', sizeof(path));
  path[MODDABLE_FILE_PATH_MAX_LEN] = '\0';
  pbl_test_assert_gt(sys_moddable_file_open(path, PBL_FS_O_READ), 0);
  pbl_test_assert_eq(strlen(s_path), 1 + PBL_FS_NAME_MAX);
}

PBL_TEST(moddable_syscalls, file_access) {
  uint8_t buf[4] = {};
  const int handle = sys_moddable_file_open("a", PBL_FS_O_READ);
  pbl_fs_read_fake.return_val = 4;
  pbl_test_assert_eq(sys_moddable_file_read(handle, 100, buf, sizeof(buf)), 4);
  pbl_test_assert_eq(pbl_fs_seek_fake.arg1_val, 100);
  pbl_test_assert_eq(sys_moddable_file_read(handle, UINT32_MAX, buf, sizeof(buf)), -EINVAL);
  pbl_test_assert_eq(sys_moddable_file_set_size(handle, UINT32_MAX), -ENOSPC);
  pbl_test_assert_eq(pbl_fs_read_fake.call_count, 1);

  static const int BAD_HANDLES[] = {0, -1, 2, MODDABLE_MAX_OPEN + 1, INT32_MAX, INT32_MIN};
  for (size_t i = 0; i < PBL_ARRAY_SIZE(BAD_HANDLES); i++) {
    pbl_test_assert_eq(sys_moddable_file_write(BAD_HANDLES[i], 0, buf, sizeof(buf)), -EBADF);
  }
  // A file is not a store
  pbl_test_assert_eq(sys_moddable_store_delete(handle, buf, 1), -EBADF);

  pbl_test_assert_panic(sys_moddable_file_read(handle, 0, nullptr, 4));
  assert_syscall_failed();
}

PBL_TEST(moddable_syscalls, unlink_open_file) {
  pbl_fs_open_fake.return_val = -EBUSY;
  pbl_test_assert_eq(sys_moddable_file_unlink("a"), -EBUSY);
  pbl_test_assert_eq(pbl_fs_unlink_fake.call_count, 0);

  pbl_fs_open_fake.return_val = 0;
  pbl_test_assert_eq(sys_moddable_file_unlink("a"), 0);
  pbl_test_assert_eq(pbl_fs_close_fake.call_count, 1);
  pbl_test_assert_eq(pbl_fs_unlink_fake.call_count, 1);
}

PBL_TEST(moddable_syscalls, dir_lists_own_files) {
  static const char *const NAMES[] = {
    "notifstr", "@00000004/xs/other", "@00000005/xs/mine", "@00000005/res", nullptr
  };
  char path[MODDABLE_FILE_PATH_MAX_LEN + 1];
  s_names = NAMES;

  pbl_test_assert_eq(sys_moddable_dir_read(path, sizeof(path)), -EBADF);
  pbl_test_assert_eq(sys_moddable_dir_open(), 0);
  pbl_test_assert_eq(sys_moddable_dir_read(path, sizeof(path)), 1);
  pbl_test_assert_str_eq(path, "mine");
  pbl_test_assert_eq(sys_moddable_dir_read(path, sizeof(path)), 0);
  sys_moddable_dir_close();
  pbl_test_assert_eq(pbl_fs_closedir_fake.call_count, 1);
}

PBL_TEST(moddable_syscalls, store_of_the_app) {
  const int handle = sys_moddable_store_open(UUID "-prefs");
  pbl_test_assert_gt(handle, 0);
  pbl_test_assert_str_eq(s_path, "/" UUID "-prefs");
  // A second open of the same file would assert
  pbl_test_assert_eq(sys_moddable_store_open(UUID "-prefs"), -EBUSY);
  pbl_test_assert_gt(sys_moddable_store_open("local-" UUID), 0);
  pbl_test_assert_eq(pbl_settings_open_fake.call_count, 2);

  // A store is not a file
  pbl_test_assert_eq(sys_moddable_file_close(handle), -EBADF);
  pbl_test_assert_eq(sys_moddable_store_close(handle), 0);
  pbl_test_assert_gt(sys_moddable_store_open(UUID "-prefs"), 0);
}

PBL_TEST(moddable_syscalls, store_of_others) {
  static const char *const NAMES[] = {
    "",
    "appdb",
    UUID,
    "{00000000-06cd-46f1-b151-240874d20773}-prefs",
    "local-{00000000-06cd-46f1-b151-240874d20773}",
    "local-" UUID "x",
    UUID "-/../appdb",
    UUID "-\\..\\appdb",
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(NAMES); i++) {
    pbl_test_assert_eq(sys_moddable_store_open(NAMES[i]), -EACCES);
  }
  pbl_test_assert_eq(pbl_settings_open_fake.call_count, 0);
}

PBL_TEST(moddable_syscalls, cleanup_closes_everything) {
  for (int i = 0; i < MODDABLE_MAX_OPEN - 1; i++) {
    pbl_test_assert_gt(sys_moddable_file_open("a", PBL_FS_O_READ), 0);
  }
  pbl_test_assert_gt(sys_moddable_store_open(UUID "-prefs"), 0);
  pbl_test_assert_eq(sys_moddable_file_open("a", PBL_FS_O_READ), -EMFILE);
  pbl_test_assert_eq(sys_moddable_store_open(UUID "-more"), -EMFILE);
  pbl_test_assert_eq(sys_moddable_dir_open(), 0);

  // The first is a file being replaced
  static int discarded[] = {0, -EINVAL};
  SET_RETURN_SEQ(pbl_fs_discard, discarded, 2);
  moddable_app_cleanup();
  pbl_test_assert_eq(pbl_fs_discard_fake.call_count, MODDABLE_MAX_OPEN - 1);
  pbl_test_assert_eq(pbl_fs_close_fake.call_count, MODDABLE_MAX_OPEN - 2);
  pbl_test_assert_eq(pbl_settings_close_fake.call_count, 1);
  pbl_test_assert_eq(pbl_fs_closedir_fake.call_count, 1);

  pbl_test_assert_gt(sys_moddable_file_open("a", PBL_FS_O_READ), 0);
}

PBL_TEST(moddable_syscalls, debugger_needs_app_logs) {
  uint8_t buf[4];
  pbl_pp_session_get_system_fake.return_val = (struct pbl_pp_session *)1;
  pbl_test_assert(!sys_moddable_debug_connect());
  pbl_test_assert_eq(sys_moddable_debug_receive(buf, sizeof(buf)), -ENOTCONN);
  pbl_test_assert_eq(sys_moddable_debug_send(buf, sizeof(buf), false), -ENOTCONN);

  app_log_is_bt_enabled_fake.return_val = true;
  pbl_test_assert(sys_moddable_debug_connect());
  pbl_test_assert(!sys_moddable_debug_is_readable());
}

PBL_TEST(moddable_syscalls, debugger_queue_is_bounded) {
  extern const struct pbl_pp_endpoint PBL_PP__ENDPOINT_NAME(PBL_PP_ENDPOINT_XSBUG);
  const struct pbl_pp_endpoint *endpoint = &PBL_PP__ENDPOINT_NAME(PBL_PP_ENDPOINT_XSBUG);
  static const uint8_t MESSAGE[4] = {1, 2, 3, 4};
  uint8_t buf[8];
  pbl_pp_session_get_system_fake.return_val = (struct pbl_pp_session *)1;
  app_log_is_bt_enabled_fake.return_val = true;

  // Reading makes room again
  pbl_test_assert(sys_moddable_debug_connect());
  for (int i = 0; i < 4096; i++) {
    endpoint->handler(nullptr, MESSAGE, sizeof(MESSAGE));
    pbl_test_assert_eq(sys_moddable_debug_receive(buf, sizeof(buf)), sizeof(MESSAGE));
  }

  // 4 KB of payload, but far more with the header of each message
  for (int i = 0; i < 1024; i++) {
    endpoint->handler(nullptr, MESSAGE, sizeof(MESSAGE));
  }
  pbl_test_assert(!sys_moddable_debug_is_readable());
  pbl_test_assert_eq(sys_moddable_debug_receive(buf, sizeof(buf)), -ENOTCONN);
}

PBL_TEST(moddable_syscalls, fatal_error_once) {
  app_manager_is_watchface_running_fake.return_val = true;
  sys_moddable_show_fatal_error("one");
  sys_moddable_show_fatal_error("two");
  pbl_test_assert_eq(main_work_call_fake.call_count, 1);
  // Not left with a broken watchface as the default
  pbl_test_assert_eq(watchface_set_default_install_id_fake.arg0_val, INSTALL_ID_INVALID);
  pbl_test_assert_eq(watchface_launch_default_fake.call_count, 1);
}
