/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/fs/pfs.h>

#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <fs/pfs/pfs.h>
#include <pbl_test.h>

// Recording backend
///////////////////////////////////////////////////////////////////////////////

static struct {
  const struct pbl_fs_mount *mp;
  char name[64];
  uint32_t flags;
  int ret;
} s_rec;

static int prv_rec_open(struct pbl_fs_file *file, const char *name, uint32_t flags) {
  s_rec.mp = file->mp;
  strncpy(s_rec.name, name, sizeof(s_rec.name) - 1);
  s_rec.flags = flags;
  return s_rec.ret;
}

static int prv_rec_close(struct pbl_fs_file *file) {
  return 0;
}

static int prv_rec_unlink(struct pbl_fs_mount *mp, const char *name) {
  s_rec.mp = mp;
  strncpy(s_rec.name, name, sizeof(s_rec.name) - 1);
  return s_rec.ret;
}

static int prv_rec_rename(struct pbl_fs_mount *mp, const char *from, const char *to) {
  s_rec.mp = mp;
  strncpy(s_rec.name, to, sizeof(s_rec.name) - 1);
  return s_rec.ret;
}

static const struct pbl_fs_ops s_rec_ops = {
  .open = prv_rec_open,
  .close = prv_rec_close,
  .unlink = prv_rec_unlink,
  .rename = prv_rec_rename,
};

static struct pbl_fs_mount s_mnt_a = {.mnt_point = "/a", .ops = &s_rec_ops};
static struct pbl_fs_mount s_mnt_ab = {.mnt_point = "/a/b", .ops = &s_rec_ops};

static int s_watch_calls;

static void prv_watch_cb(void *user_data) {
  s_watch_calls += (int)(uintptr_t)user_data;
}

// PFS helpers
///////////////////////////////////////////////////////////////////////////////

static void prv_create(const char *path, size_t size, uint8_t fill) {
  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, path, PBL_FS_O_RDWR | PBL_FS_O_CREATE), 0);
  pbl_test_assert_eq(pbl_fs_size(&file), 0);
  pbl_test_assert_eq(pbl_fs_truncate(&file, size), 0);
  pbl_test_assert_eq(pbl_fs_size(&file), size);

  uint8_t buf[size];
  memset(buf, fill, size);
  pbl_test_assert_eq(pbl_fs_write(&file, buf, size), size);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
}

static void prv_assert_content(const char *path, size_t size, uint8_t fill) {
  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, path, PBL_FS_O_READ), 0);
  pbl_test_assert_eq(pbl_fs_size(&file), size);

  uint8_t buf[size];
  pbl_test_assert_eq(pbl_fs_read(&file, buf, size), size);
  for (size_t i = 0; i < size; i++) {
    pbl_test_assert_eq(buf[i], fill);
  }
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
}

static bool prv_exists(const char *path) {
  struct pbl_fs_dirent entry;
  return pbl_fs_stat(path, &entry) == 0;
}

// Setup
///////////////////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(fs) {
  s_rec = (typeof(s_rec)){};
  s_watch_calls = 0;
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
}

PBL_TEST_TEARDOWN(fs) {
  pbl_fs_unmount(&s_mnt_a);
  pbl_fs_unmount(&s_mnt_ab);
  fake_spi_flash_cleanup();
}

// Core
///////////////////////////////////////////////////////////////////////////////

PBL_TEST(fs, mount_rejects_bad_mount_points) {
  struct pbl_fs_mount bad[] = {
    {.mnt_point = "", .ops = &s_rec_ops},  {.mnt_point = "//", .ops = &s_rec_ops},
    {.mnt_point = "a", .ops = &s_rec_ops}, {.mnt_point = "/a/", .ops = &s_rec_ops},
    {.mnt_point = "/a", .ops = nullptr},
  };
  for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
    pbl_test_assert_eq(pbl_fs_mount(&bad[i]), -EINVAL);
  }

  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_a), 0);
  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_a), -EBUSY);
  struct pbl_fs_mount dup = {.mnt_point = "/a", .ops = &s_rec_ops};
  pbl_test_assert_eq(pbl_fs_mount(&dup), -EBUSY);
}

PBL_TEST(fs, paths_resolve_to_the_longest_mount) {
  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_a), 0);
  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_ab), 0);

  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, "/a/x/y", PBL_FS_O_READ), 0);
  pbl_test_assert(s_rec.mp == &s_mnt_a);
  pbl_test_assert_str_eq(s_rec.name, "x/y");
  pbl_fs_close(&file);

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/b/c", PBL_FS_O_READ), 0);
  pbl_test_assert(s_rec.mp == &s_mnt_ab);
  pbl_test_assert_str_eq(s_rec.name, "c");
  pbl_fs_close(&file);

  // A mount point only matches whole path components
  pbl_test_assert_eq(pbl_fs_open(&file, "/a/bc", PBL_FS_O_READ), 0);
  pbl_test_assert(s_rec.mp == &s_mnt_a);
  pbl_test_assert_str_eq(s_rec.name, "bc");
  pbl_fs_close(&file);

  pbl_test_assert_eq(pbl_fs_open(&file, "/ab", PBL_FS_O_READ), -ENOENT);
  pbl_test_assert_eq(pbl_fs_open(&file, "a/x", PBL_FS_O_READ), -ENOENT);
  pbl_test_assert_eq(pbl_fs_open(&file, "/a", PBL_FS_O_READ), -EISDIR);

  pbl_test_assert_eq(pbl_fs_unmount(&s_mnt_ab), 0);
  pbl_test_assert_eq(pbl_fs_open(&file, "/a/b/c", PBL_FS_O_READ), 0);
  pbl_test_assert(s_rec.mp == &s_mnt_a);
  pbl_test_assert_str_eq(s_rec.name, "b/c");
  pbl_fs_close(&file);
}

PBL_TEST(fs, paths_outside_other_mounts_resolve_to_the_root) {
  struct pbl_fs_mount root = {.mnt_point = "/", .ops = &s_rec_ops};
  pbl_test_assert_eq(pbl_fs_mount(&root), -EBUSY);

  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_a), 0);
  prv_create("/ab", 16, 0x11);
  prv_assert_content("/ab", 16, 0x11);

  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, "/a/x", PBL_FS_O_READ), 0);
  pbl_test_assert(s_rec.mp == &s_mnt_a);
  pbl_fs_close(&file);

  // Unmounted, the path reaches the root file system again
  pbl_test_assert_eq(pbl_fs_unmount(&s_mnt_a), 0);
  prv_create("/a/x", 16, 0x22);
  prv_assert_content("/a/x", 16, 0x22);
}

PBL_TEST(fs, unsupported_operations) {
  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_a), 0);

  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, "/a/x", PBL_FS_O_RDWR), 0);
  uint8_t byte = 0;
  pbl_test_assert_eq(pbl_fs_read(&file, &byte, 1), -ENOTSUP);
  pbl_test_assert_eq(pbl_fs_write(&file, &byte, 1), -ENOTSUP);
  pbl_test_assert_eq(pbl_fs_seek(&file, 0, PBL_FS_SEEK_SET), -ENOTSUP);
  pbl_test_assert_eq(pbl_fs_seek(&file, 0, 42), -EINVAL);
  pbl_test_assert_eq(pbl_fs_sync(&file), 0);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
  pbl_test_assert_eq(pbl_fs_close(&file), -EBADF);

  pbl_test_assert_eq(pbl_fs_mkdir("/a/d"), -ENOTSUP);
  pbl_test_assert_eq(pbl_fs_format("/a"), -ENOTSUP);
  pbl_test_assert_eq(pbl_fs_format("/a/x"), -ENOENT);
  struct pbl_fs_statvfs stat;
  pbl_test_assert_eq(pbl_fs_statvfs("/a", &stat), -ENOTSUP);
}

PBL_TEST(fs, access_modes) {
  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_a), 0);

  struct pbl_fs_file file;
  uint8_t byte = 0;
  pbl_test_assert_eq(pbl_fs_open(&file, "/a/x", PBL_FS_O_READ), 0);
  pbl_test_assert_eq(pbl_fs_write(&file, &byte, 1), -EACCES);
  pbl_test_assert_eq(pbl_fs_truncate(&file, 1), -EACCES);
  pbl_fs_close(&file);

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/x", PBL_FS_O_WRITE), 0);
  pbl_test_assert_eq(pbl_fs_read(&file, &byte, 1), -EACCES);
  pbl_fs_close(&file);

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/x", PBL_FS_O_REPLACE), 0);
  pbl_test_assert_eq(s_rec.flags, PBL_FS_O_REPLACE | PBL_FS_O_WRITE);
  pbl_fs_close(&file);
}

PBL_TEST(fs, failed_open_leaves_handle_closed) {
  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_a), 0);

  s_rec.ret = -EIO;
  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, "/a/x", PBL_FS_O_RDWR), -EIO);
  pbl_test_assert_eq(pbl_fs_close(&file), -EBADF);
}

PBL_TEST(fs, discard_needs_a_replace_file) {
  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_a), 0);

  struct pbl_fs_file file = {};
  pbl_test_assert_eq(pbl_fs_discard(&file), -EBADF);

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/x", PBL_FS_O_RDWR), 0);
  pbl_test_assert_eq(pbl_fs_discard(&file), -EINVAL);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);

  // The backend has no discard
  pbl_test_assert_eq(pbl_fs_open(&file, "/a/x", PBL_FS_O_REPLACE), 0);
  pbl_test_assert_eq(pbl_fs_discard(&file), -ENOTSUP);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
}

PBL_TEST(fs, rename_stays_on_one_mount) {
  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_a), 0);
  pbl_test_assert_eq(pbl_fs_rename("/a/x", "/x"), -EXDEV);
  pbl_test_assert_eq(pbl_fs_rename("/a/x", "/a/y"), 0);
  pbl_test_assert_str_eq(s_rec.name, "y");
  pbl_test_assert_eq(pbl_fs_rename("/x", "/y"), -ENOTSUP);
}

PBL_TEST(fs, watches) {
  struct pbl_fs_watch *closed =
      pbl_fs_watch_add("/w", PBL_FS_WATCH_CLOSED, prv_watch_cb, (void *)1);
  struct pbl_fs_watch *removed =
      pbl_fs_watch_add("/w", PBL_FS_WATCH_REMOVED, prv_watch_cb, (void *)10);
  struct pbl_fs_watch *other =
      pbl_fs_watch_add("/other", PBL_FS_WATCH_ALL, prv_watch_cb, (void *)100);

  prv_create("/w", 16, 0xaa);
  pbl_test_assert_eq(s_watch_calls, 1);

  // Read-only use is not a change
  prv_assert_content("/w", 16, 0xaa);
  pbl_test_assert_eq(s_watch_calls, 1);

  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, "/w", PBL_FS_O_RDWR), 0);
  pbl_fs_close(&file);
  pbl_test_assert_eq(s_watch_calls, 2);

  pbl_test_assert_eq(pbl_fs_unlink("/w"), 0);
  pbl_test_assert_eq(s_watch_calls, 12);
  pbl_test_assert_eq(pbl_fs_unlink("/w"), -ENOENT);
  pbl_test_assert_eq(s_watch_calls, 12);

  pbl_fs_watch_remove(closed);
  pbl_fs_watch_remove(removed);
  prv_create("/w", 16, 0xaa);
  pbl_test_assert_eq(s_watch_calls, 12);

  pbl_fs_watch_remove(other);
}

// PFS
///////////////////////////////////////////////////////////////////////////////

PBL_TEST(fs, pfs_create_needs_a_size) {
  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, "/f", PBL_FS_O_READ), -ENOENT);
  pbl_test_assert_eq(pbl_fs_open(&file, "/f", PBL_FS_O_RDWR), -ENOENT);

  // A file is only created once it has a size
  pbl_test_assert_eq(pbl_fs_open(&file, "/f", PBL_FS_O_RDWR | PBL_FS_O_CREATE), 0);
  pbl_test_assert_eq(pbl_fs_size(&file), 0);
  uint8_t byte = 0x55;
  pbl_test_assert_eq(pbl_fs_read(&file, &byte, 1), 0);
  pbl_test_assert_eq(pbl_fs_write(&file, &byte, 1), -EFBIG);
  pbl_test_assert_eq(pbl_fs_truncate(&file, 0), 0);
  pbl_test_assert(!prv_exists("/f"));
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
  pbl_test_assert(!prv_exists("/f"));

  prv_create("/f", 100, 0x12);
  prv_assert_content("/f", 100, 0x12);

  struct pbl_fs_dirent entry;
  pbl_test_assert_eq(pbl_fs_stat("/f", &entry), 0);
  pbl_test_assert_eq(entry.type, PBL_FS_DIR_ENTRY_FILE);
  pbl_test_assert_eq(entry.size, 100);
  pbl_test_assert_str_eq(entry.name, "f");
}

PBL_TEST(fs, pfs_files_have_a_fixed_size) {
  prv_create("/f", 10, 0x00);

  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, "/f", PBL_FS_O_RDWR | PBL_FS_O_CREATE), 0);
  pbl_test_assert_eq(pbl_fs_size(&file), 10);
  pbl_test_assert_eq(pbl_fs_truncate(&file, 10), 0);
  pbl_test_assert_eq(pbl_fs_truncate(&file, 20), -ENOTSUP);
  pbl_test_assert_eq(pbl_fs_truncate(&file, 5), -ENOTSUP);

  uint8_t buf[16] = {};
  pbl_test_assert_eq(pbl_fs_seek(&file, 8, PBL_FS_SEEK_SET), 8);
  pbl_test_assert_eq(pbl_fs_write(&file, buf, 3), -EFBIG);
  pbl_test_assert_eq(pbl_fs_tell(&file), 8);
  pbl_test_assert_eq(pbl_fs_read(&file, buf, sizeof(buf)), 2);
  pbl_test_assert_eq(pbl_fs_read(&file, buf, sizeof(buf)), 0);
  pbl_test_assert_eq(pbl_fs_tell(&file), 10);

  pbl_test_assert_eq(pbl_fs_seek(&file, -4, PBL_FS_SEEK_END), 6);
  pbl_test_assert_eq(pbl_fs_seek(&file, 2, PBL_FS_SEEK_CUR), 8);
  pbl_test_assert_eq(pbl_fs_seek(&file, 1, PBL_FS_SEEK_END), -EINVAL);
  pbl_test_assert_eq(pbl_fs_seek(&file, -1, PBL_FS_SEEK_SET), -EINVAL);
  pbl_test_assert_eq(pbl_fs_tell(&file), 8);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
}

PBL_TEST(fs, pfs_new_space_reads_as_erased_flash) {
  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, "/f", PBL_FS_O_RDWR | PBL_FS_O_CREATE), 0);
  pbl_test_assert_eq(pbl_fs_truncate(&file, 4), 0);
  uint8_t buf[4];
  pbl_test_assert_eq(pbl_fs_read(&file, buf, sizeof(buf)), sizeof(buf));
  for (size_t i = 0; i < sizeof(buf); i++) {
    pbl_test_assert_eq(buf[i], 0xff);
  }
  pbl_fs_close(&file);
}

PBL_TEST(fs, pfs_replace) {
  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, "/r", PBL_FS_O_REPLACE), -ENOENT);

  // With PBL_FS_O_CREATE, a missing file is created as usual
  pbl_test_assert_eq(pbl_fs_open(&file, "/r", PBL_FS_O_REPLACE | PBL_FS_O_CREATE), 0);
  pbl_test_assert_eq(pbl_fs_truncate(&file, 8), 0);
  uint8_t old_data[8];
  memset(old_data, 0x11, sizeof(old_data));
  pbl_test_assert_eq(pbl_fs_write(&file, old_data, sizeof(old_data)), sizeof(old_data));
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
  prv_assert_content("/r", 8, 0x11);

  // The current version stays readable, with its size, until the new one is closed
  struct pbl_fs_file current;
  pbl_test_assert_eq(pbl_fs_open(&file, "/r", PBL_FS_O_REPLACE | PBL_FS_O_READ), 0);
  pbl_test_assert_eq(pbl_fs_size(&file), 0);
  pbl_test_assert_eq(pbl_fs_truncate(&file, 12), 0);
  uint8_t new_data[12];
  memset(new_data, 0x22, sizeof(new_data));
  pbl_test_assert_eq(pbl_fs_write(&file, new_data, sizeof(new_data)), sizeof(new_data));
  prv_assert_content("/r", 8, 0x11);
  pbl_test_assert_eq(pbl_fs_open(&current, "/r", PBL_FS_O_READ), 0);
  pbl_test_assert_eq(pbl_fs_size(&current), 8);
  pbl_test_assert_eq(pbl_fs_close(&current), 0);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
  prv_assert_content("/r", 12, 0x22);

  // A replacement without a size changes nothing
  pbl_test_assert_eq(pbl_fs_open(&file, "/r", PBL_FS_O_REPLACE), 0);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
  prv_assert_content("/r", 12, 0x22);
}

PBL_TEST(fs, pfs_replace_survives_a_reboot_before_close) {
  prv_create("/r", 8, 0x11);

  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, "/r", PBL_FS_O_REPLACE), 0);
  pbl_test_assert_eq(pbl_fs_truncate(&file, 8), 0);
  uint8_t new_data[8];
  memset(new_data, 0x22, sizeof(new_data));
  pbl_test_assert_eq(pbl_fs_write(&file, new_data, sizeof(new_data)), sizeof(new_data));

  // Reboot without closing
  extern void pfs_reset_all_state(void);
  pfs_reset_all_state();
  fake_pfs_mount();

  prv_assert_content("/r", 8, 0x11);
}

PBL_TEST(fs, pfs_discard_keeps_the_current_version) {
  prv_create("/r", 8, 0x11);
  struct pbl_fs_watch *watch = pbl_fs_watch_add("/r", PBL_FS_WATCH_ALL, prv_watch_cb, (void *)1);

  // The current version stays open and usable
  struct pbl_fs_file current;
  pbl_test_assert_eq(pbl_fs_open(&current, "/r", PBL_FS_O_READ), 0);

  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, "/r", PBL_FS_O_REPLACE), 0);
  pbl_test_assert_eq(pbl_fs_truncate(&file, 12), 0);
  uint8_t new_data[12];
  memset(new_data, 0x22, sizeof(new_data));
  pbl_test_assert_eq(pbl_fs_write(&file, new_data, sizeof(new_data)), sizeof(new_data));
  pbl_test_assert_eq(pbl_fs_discard(&file), 0);
  pbl_test_assert_eq(pbl_fs_close(&file), -EBADF);
  pbl_test_assert_eq(s_watch_calls, 0);

  uint8_t byte;
  pbl_test_assert_eq(pbl_fs_read(&current, &byte, 1), 1);
  pbl_test_assert_eq(byte, 0x11);
  pbl_test_assert_eq(pbl_fs_close(&current), 0);
  prv_assert_content("/r", 8, 0x11);

  // A replacement without a size has nothing to drop
  pbl_test_assert_eq(pbl_fs_open(&file, "/r", PBL_FS_O_REPLACE), 0);
  pbl_test_assert_eq(pbl_fs_discard(&file), 0);
  prv_assert_content("/r", 8, 0x11);

  // Nothing is left behind: the file can be replaced, and survives a reboot
  pbl_test_assert_eq(pbl_fs_open(&file, "/r", PBL_FS_O_REPLACE), 0);
  pbl_test_assert_eq(pbl_fs_truncate(&file, 12), 0);
  pbl_test_assert_eq(pbl_fs_discard(&file), 0);
  extern void pfs_reset_all_state(void);
  pfs_reset_all_state();
  fake_pfs_mount();
  prv_assert_content("/r", 8, 0x11);

  pbl_fs_watch_remove(watch);
}

PBL_TEST(fs, pfs_discard_removes_a_created_file) {
  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, "/r", PBL_FS_O_REPLACE | PBL_FS_O_CREATE), 0);
  pbl_test_assert_eq(pbl_fs_truncate(&file, 8), 0);
  pbl_test_assert_eq(pbl_fs_discard(&file), 0);
  pbl_test_assert(!prv_exists("/r"));

  pbl_test_assert_eq(pbl_fs_open(&file, "/r", PBL_FS_O_REPLACE | PBL_FS_O_CREATE), 0);
  pbl_test_assert_eq(pbl_fs_discard(&file), 0);
  pbl_test_assert(!prv_exists("/r"));
}

PBL_TEST(fs, pfs_open_once) {
  prv_create("/f", 4, 0);

  struct pbl_fs_file a;
  struct pbl_fs_file b;
  pbl_test_assert_eq(pbl_fs_open(&a, "/f", PBL_FS_O_READ), 0);
  pbl_test_assert_eq(pbl_fs_open(&b, "/f", PBL_FS_O_READ), -EBUSY);
  pbl_fs_close(&a);
}

PBL_TEST(fs, pfs_too_many_open_files) {
  struct pbl_fs_file files[9];
  char path[16];
  for (int i = 0; i < 9; i++) {
    snprintf(path, sizeof(path), "/f%d", i);
    prv_create(path, 4, 0);
  }

  for (int i = 0; i < 8; i++) {
    snprintf(path, sizeof(path), "/f%d", i);
    pbl_test_assert_eq(pbl_fs_open(&files[i], path, PBL_FS_O_READ), 0);
  }
  pbl_test_assert_eq(pbl_fs_open(&files[8], "/f8", PBL_FS_O_READ), -EMFILE);

  for (int i = 0; i < 8; i++) {
    pbl_fs_close(&files[i]);
  }
}

PBL_TEST(fs, pfs_names) {
  char path[sizeof("/") + PBL_FS_NAME_MAX + 1] = "/";
  memset(path + 1, 'n', PBL_FS_NAME_MAX);
  path[1 + PBL_FS_NAME_MAX] = '\0';
  prv_create(path, 4, 0x33);
  prv_assert_content(path, 4, 0x33);

  path[1 + PBL_FS_NAME_MAX] = 'n';
  path[1 + PBL_FS_NAME_MAX + 1] = '\0';
  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, path, PBL_FS_O_RDWR | PBL_FS_O_CREATE), -ENAMETOOLONG);

  // No directories: names may contain '/'
  prv_create("/@00000001/app", 4, 0x44);
  prv_assert_content("/@00000001/app", 4, 0x44);
}

PBL_TEST(fs, pfs_readdir) {
  prv_create("/one", 10, 0);
  prv_create("/two", 20, 0);
  prv_create("/@00000001/res", 30, 0);

  struct pbl_fs_dir dir;
  pbl_test_assert_eq(pbl_fs_opendir(&dir, "/sub"), -ENOENT);
  pbl_test_assert_eq(pbl_fs_opendir(&dir, "/"), 0);

  // Removing files while listing does not change what is listed
  pbl_test_assert_eq(pbl_fs_unlink("/two"), 0);

  int seen = 0;
  struct pbl_fs_dirent entry;
  while ((pbl_fs_readdir(&dir, &entry) == 0) && (entry.name[0] != '\0')) {
    pbl_test_assert_eq(entry.type, PBL_FS_DIR_ENTRY_FILE);
    if (strcmp(entry.name, "one") == 0) {
      pbl_test_assert_eq(entry.size, 10);
      seen |= 1;
    } else if (strcmp(entry.name, "@00000001/res") == 0) {
      pbl_test_assert_eq(entry.size, 30);
      seen |= 2;
    } else if (strcmp(entry.name, "two") == 0) {
      seen |= 4;
    }
  }
  pbl_test_assert_eq(pbl_fs_closedir(&dir), 0);
  pbl_test_assert(seen & 1);
  pbl_test_assert(seen & 2);

  pbl_test_assert_eq(pbl_fs_opendir(&dir, "/"), 0);
  pbl_test_assert_eq(pbl_fs_closedir(&dir), 0);
}

PBL_TEST(fs, pfs_statvfs_and_format) {
  struct pbl_fs_statvfs before;
  pbl_test_assert_eq(pbl_fs_statvfs("/", &before), 0);
  pbl_test_assert(before.f_blocks > 0);
  pbl_test_assert(before.f_bfree < before.f_blocks);

  prv_create("/big", 10000, 0);
  struct pbl_fs_statvfs after;
  pbl_test_assert_eq(pbl_fs_statvfs("/", &after), 0);
  pbl_test_assert(after.f_bfree * after.f_frsize < before.f_bfree * before.f_frsize);

  pbl_test_assert_eq(pbl_fs_format("/"), 0);
  pbl_test_assert(!prv_exists("/big"));
  pbl_test_assert_eq(pbl_fs_statvfs("/", &after), 0);
  pbl_test_assert_eq(after.f_bfree, before.f_bfree);
}

PBL_TEST(fs, pfs_optimal_size) {
  pbl_test_assert_eq(pbl_fs_pfs_optimal_size("/abc", 10),
                     pfs_sector_optimal_size(10, strlen("abc")));
  pbl_test_assert_eq(pbl_fs_pfs_optimal_size("abc", 10), -EINVAL);

  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_a), 0);
  pbl_test_assert_eq(pbl_fs_pfs_optimal_size("/a/abc", 10), -EINVAL);
}

PBL_TEST(fs, pfs_format_hint_flags) {
  prv_create("/f", 4, 0x77);

  struct pbl_fs_file file;
  pbl_test_assert_eq(
      pbl_fs_open(&file, "/f",
                  PBL_FS_O_READ | PBL_FS_O_PFS_SKIP_HDR_CRC_CHECK | PBL_FS_O_PFS_USE_PAGE_CACHE),
      0);
  uint8_t buf[4];
  pbl_test_assert_eq(pbl_fs_read(&file, buf, sizeof(buf)), sizeof(buf));
  pbl_test_assert_eq(buf[0], 0x77);
  pbl_fs_close(&file);
}

// Files written through the PFS API and through the file system API are the same files.
PBL_TEST(fs, pfs_on_flash_compatibility) {
  int fd = pfs_open("legacy", OP_FLAG_WRITE, FILE_TYPE_STATIC, 6);
  pbl_test_assert(fd >= 0);
  pbl_test_assert_eq(pfs_write(fd, "legacy", 6), 6);
  pfs_close(fd);

  struct pbl_fs_file file;
  char buf[6];
  pbl_test_assert_eq(pbl_fs_open(&file, "/legacy", PBL_FS_O_READ), 0);
  pbl_test_assert_eq(pbl_fs_read(&file, buf, sizeof(buf)), sizeof(buf));
  pbl_test_assert(memcmp(buf, "legacy", 6) == 0);
  pbl_fs_close(&file);

  pbl_test_assert_eq(fake_pfs_create(&file, "/modern", 6), 0);
  pbl_test_assert_eq(pbl_fs_write(&file, "modern", 6), 6);
  pbl_fs_close(&file);

  // Survives a reboot
  extern void pfs_reset_all_state(void);
  pfs_reset_all_state();
  fake_pfs_mount();

  fd = pfs_open("modern", OP_FLAG_READ, FILE_TYPE_STATIC, 0);
  pbl_test_assert(fd >= 0);
  pbl_test_assert_eq(pfs_get_file_size(fd), 6);
  pbl_test_assert_eq(pfs_read(fd, buf, sizeof(buf)), sizeof(buf));
  pbl_test_assert(memcmp(buf, "modern", 6) == 0);
  pfs_close(fd);
}
