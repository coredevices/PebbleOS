/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdbool.h>
#include <string.h>

#include <pbl/drivers/disk.h>
#include <pbl/fs/fat.h>
#include <pbl/fs/fs.h>

#include <fake_pbl_malloc.h>
#include <pbl_test.h>

// Disks in RAM
///////////////////////////////////////////////////////////////////////////////

#define SECTOR_SIZE  512U
#define SECTOR_COUNT 2048U

struct test_disk {
  struct pbl_disk disk;
  uint8_t (*data)[SECTOR_SIZE];
  uint32_t sector_size;
  bool read_only;
};

static uint8_t s_data_a[SECTOR_COUNT][SECTOR_SIZE];
static uint8_t s_data_b[SECTOR_COUNT][SECTOR_SIZE];

static const struct test_disk *prv_test_disk(const struct pbl_disk *disk) {
  return (const struct test_disk *)disk;
}

static int prv_get_info(const struct pbl_disk *disk, struct pbl_disk_info *info) {
  *info = (struct pbl_disk_info){
    .sector_size =
        (prv_test_disk(disk)->sector_size != 0U) ? prv_test_disk(disk)->sector_size : SECTOR_SIZE,
    .sector_count = SECTOR_COUNT,
    .read_only = prv_test_disk(disk)->read_only,
  };

  return 0;
}

static int prv_read(const struct pbl_disk *disk, uint32_t sector, uint32_t count, void *buf) {
  memcpy(buf, prv_test_disk(disk)->data[sector], count * SECTOR_SIZE);
  return 0;
}

static int prv_write(const struct pbl_disk *disk, uint32_t sector, uint32_t count,
                     const void *buf) {
  memcpy(prv_test_disk(disk)->data[sector], buf, count * SECTOR_SIZE);
  return 0;
}

static const struct pbl_disk_ops s_ops = {
  .get_info = prv_get_info,
  .read = prv_read,
  .write = prv_write,
};

PBL_DISK_STATE_DEFINE(s_disk_a);
static struct test_disk s_disk_a = {
  .disk = PBL_DISK_INIT(s_disk_a, "a", nullptr, &s_ops),
  .data = s_data_a,
};

PBL_DISK_STATE_DEFINE(s_disk_b);
static struct test_disk s_disk_b = {
  .disk = PBL_DISK_INIT(s_disk_b, "b", nullptr, &s_ops),
  .data = s_data_b,
};

static struct pbl_fs_mount s_mnt_a = {
  .mnt_point = "/a",
  .ops = &pbl_fs_fat_ops,
  .fs_data = (void *)&s_disk_a.disk,
};

static struct pbl_fs_mount s_mnt_b = {
  .mnt_point = "/b",
  .ops = &pbl_fs_fat_ops,
  .fs_data = (void *)&s_disk_b.disk,
};

// Helpers
///////////////////////////////////////////////////////////////////////////////

static void prv_write_file(const char *path, const char *data) {
  struct pbl_fs_file file;

  pbl_test_assert_eq(pbl_fs_open(&file, path, PBL_FS_O_WRITE | PBL_FS_O_CREATE), 0);
  pbl_test_assert_eq(pbl_fs_write(&file, data, strlen(data)), strlen(data));
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
}

static void prv_assert_file(const char *path, const char *data) {
  struct pbl_fs_file file;
  char buf[64] = {0};

  pbl_test_assert_eq(pbl_fs_open(&file, path, PBL_FS_O_READ), 0);
  pbl_test_assert_eq(pbl_fs_size(&file), strlen(data));
  pbl_test_assert_eq(pbl_fs_read(&file, buf, sizeof(buf) - 1U), strlen(data));
  pbl_test_assert_str_eq(buf, data);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
}

static bool prv_listed(const char *path, const char *name, enum pbl_fs_dir_entry_type type) {
  struct pbl_fs_dirent entry;
  struct pbl_fs_dir dir;
  bool found = false;

  pbl_test_assert_eq(pbl_fs_opendir(&dir, path), 0);
  for (;;) {
    pbl_test_assert_eq(pbl_fs_readdir(&dir, &entry), 0);
    if (entry.name[0] == '\0') {
      break;
    }
    if (strcmp(entry.name, name) == 0) {
      pbl_test_assert_eq(entry.type, type);
      found = true;
    }
  }
  pbl_test_assert_eq(pbl_fs_closedir(&dir), 0);

  return found;
}

// Setup
///////////////////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(fat) {
  fake_pbl_malloc_clear_tracking();
  memset(s_data_a, 0, sizeof(s_data_a));
  memset(s_data_b, 0, sizeof(s_data_b));
  s_disk_a.read_only = false;
  s_disk_b.read_only = false;
  s_disk_b.sector_size = 0U;
  pbl_test_assert_eq(pbl_device_init(&s_disk_a.disk.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_disk_b.disk.dev), 0);

  pbl_test_assert_eq(pbl_fs_fat_mkfs(&s_disk_a.disk, "TEST"), 0);
  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_a), 0);
}

PBL_TEST_TEARDOWN(fat) {
  (void)pbl_fs_unmount(&s_mnt_a);
  (void)pbl_fs_unmount(&s_mnt_b);
  fake_pbl_malloc_check_net_allocs();
}

// Tests
///////////////////////////////////////////////////////////////////////////////

PBL_TEST(fat, write_read) {
  struct pbl_fs_file file;
  char buf[16] = {0};

  prv_write_file("/a/hello.txt", "Hello, disk!");
  prv_assert_file("/a/hello.txt", "Hello, disk!");

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/hello.txt", PBL_FS_O_READ), 0);
  pbl_test_assert_eq(pbl_fs_seek(&file, 7, PBL_FS_SEEK_SET), 7);
  pbl_test_assert_eq(pbl_fs_tell(&file), 7);
  pbl_test_assert_eq(pbl_fs_read(&file, buf, sizeof(buf)), 5);
  pbl_test_assert_str_eq(buf, "disk!");
  pbl_test_assert_eq(pbl_fs_read(&file, buf, sizeof(buf)), 0);
  pbl_test_assert_eq(pbl_fs_seek(&file, -5, PBL_FS_SEEK_END), 7);
  pbl_test_assert_eq(pbl_fs_seek(&file, 1, PBL_FS_SEEK_END), -EINVAL);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
}

PBL_TEST(fat, append) {
  struct pbl_fs_file file;

  prv_write_file("/a/log", "one");
  pbl_test_assert_eq(pbl_fs_open(&file, "/a/log", PBL_FS_O_RDWR), 0);
  pbl_test_assert_eq(pbl_fs_seek(&file, 0, PBL_FS_SEEK_END), 3);
  pbl_test_assert_eq(pbl_fs_write(&file, ",two", 4), 4);
  pbl_test_assert_eq(pbl_fs_sync(&file), 0);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);

  prv_assert_file("/a/log", "one,two");
}

PBL_TEST(fat, open_missing) {
  struct pbl_fs_file file;

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/missing", PBL_FS_O_READ), -ENOENT);
  pbl_test_assert_eq(pbl_fs_open(&file, "/a/no/such/dir", PBL_FS_O_WRITE | PBL_FS_O_CREATE),
                     -ENOENT);
}

PBL_TEST(fat, long_names) {
  static const char name[] = "a file name longer than eight dot three.data";
  struct pbl_fs_dirent entry;

  prv_write_file("/a/a file name longer than eight dot three.data", "long");
  pbl_test_assert(prv_listed("/a", name, PBL_FS_DIR_ENTRY_FILE));
  pbl_test_assert_eq(pbl_fs_stat("/a/a file name longer than eight dot three.data", &entry), 0);
  pbl_test_assert_str_eq(entry.name, name);
  pbl_test_assert_eq(entry.size, 4);
}

PBL_TEST(fat, directories) {
  struct pbl_fs_dirent entry;

  pbl_test_assert_eq(pbl_fs_mkdir("/a/dir"), 0);
  pbl_test_assert_eq(pbl_fs_mkdir("/a/dir"), -EEXIST);
  pbl_test_assert_eq(pbl_fs_mkdir("/a/dir/sub"), 0);
  prv_write_file("/a/dir/sub/file", "deep");

  pbl_test_assert_eq(pbl_fs_stat("/a/dir", &entry), 0);
  pbl_test_assert_eq(entry.type, PBL_FS_DIR_ENTRY_DIR);
  pbl_test_assert_eq(pbl_fs_stat("/a", &entry), 0);
  pbl_test_assert_eq(entry.type, PBL_FS_DIR_ENTRY_DIR);

  pbl_test_assert(prv_listed("/a", "dir", PBL_FS_DIR_ENTRY_DIR));
  pbl_test_assert(prv_listed("/a/dir", "sub", PBL_FS_DIR_ENTRY_DIR));
  pbl_test_assert(prv_listed("/a/dir/sub", "file", PBL_FS_DIR_ENTRY_FILE));
  prv_assert_file("/a/dir/sub/file", "deep");

  pbl_test_assert_eq(pbl_fs_unlink("/a/dir/sub"), -EACCES);
  pbl_test_assert_eq(pbl_fs_unlink("/a/dir/sub/file"), 0);
  pbl_test_assert_eq(pbl_fs_unlink("/a/dir/sub"), 0);
  pbl_test_assert(!prv_listed("/a/dir", "sub", PBL_FS_DIR_ENTRY_DIR));
}

PBL_TEST(fat, unlink) {
  struct pbl_fs_dirent entry;

  prv_write_file("/a/gone", "x");
  pbl_test_assert_eq(pbl_fs_unlink("/a/gone"), 0);
  pbl_test_assert_eq(pbl_fs_stat("/a/gone", &entry), -ENOENT);
  pbl_test_assert_eq(pbl_fs_unlink("/a/gone"), -ENOENT);
}

PBL_TEST(fat, rename) {
  struct pbl_fs_dirent entry;

  prv_write_file("/a/old", "old");
  pbl_test_assert_eq(pbl_fs_mkdir("/a/dir"), 0);
  pbl_test_assert_eq(pbl_fs_rename("/a/old", "/a/dir/new"), 0);
  pbl_test_assert_eq(pbl_fs_stat("/a/old", &entry), -ENOENT);
  prv_assert_file("/a/dir/new", "old");

  prv_write_file("/a/other", "other");
  pbl_test_assert_eq(pbl_fs_rename("/a/other", "/a/dir/new"), 0);
  prv_assert_file("/a/dir/new", "other");
  pbl_test_assert_eq(pbl_fs_stat("/a/other", &entry), -ENOENT);
}

PBL_TEST(fat, truncate) {
  static const uint8_t zeros[7];
  struct pbl_fs_file file;
  uint8_t buf[16];

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/t", PBL_FS_O_RDWR | PBL_FS_O_CREATE), 0);
  pbl_test_assert_eq(pbl_fs_write(&file, "abc", 3), 3);
  pbl_test_assert_eq(pbl_fs_truncate(&file, 10), 0);
  pbl_test_assert_eq(pbl_fs_size(&file), 10);
  pbl_test_assert_eq(pbl_fs_tell(&file), 3);
  pbl_test_assert_eq(pbl_fs_read(&file, buf, sizeof(buf)), 7);
  pbl_test_assert_mem_eq(buf, zeros, sizeof(zeros));

  pbl_test_assert_eq(pbl_fs_truncate(&file, 2), 0);
  pbl_test_assert_eq(pbl_fs_size(&file), 2);
  pbl_test_assert_eq(pbl_fs_tell(&file), 2);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);

  prv_assert_file("/a/t", "ab");
}

PBL_TEST(fat, seek_past_end) {
  static const uint8_t zeros[100];
  struct pbl_fs_file file;
  uint8_t buf[101];

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/sparse", PBL_FS_O_RDWR | PBL_FS_O_CREATE), 0);
  pbl_test_assert_eq(pbl_fs_seek(&file, 100, PBL_FS_SEEK_SET), 100);
  pbl_test_assert_eq(pbl_fs_write(&file, "x", 1), 1);
  pbl_test_assert_eq(pbl_fs_size(&file), 101);
  pbl_test_assert_eq(pbl_fs_seek(&file, 0, PBL_FS_SEEK_SET), 0);
  pbl_test_assert_eq(pbl_fs_read(&file, buf, sizeof(buf)), 101);
  pbl_test_assert_mem_eq(buf, zeros, sizeof(zeros));
  pbl_test_assert_eq(buf[100], 'x');
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
}

PBL_TEST(fat, large_file) {
  static uint8_t data[20000];
  static uint8_t buf[sizeof(data)];
  struct pbl_fs_file file;

  for (size_t i = 0; i < sizeof(data); i++) {
    data[i] = (uint8_t)(i * 7U);
  }

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/large", PBL_FS_O_WRITE | PBL_FS_O_CREATE), 0);
  pbl_test_assert_eq(pbl_fs_write(&file, data, sizeof(data)), sizeof(data));
  pbl_test_assert_eq(pbl_fs_close(&file), 0);

  pbl_test_assert_eq(pbl_fs_unmount(&s_mnt_a), 0);
  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_a), 0);

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/large", PBL_FS_O_READ), 0);
  pbl_test_assert_eq(pbl_fs_read(&file, buf, sizeof(buf)), sizeof(buf));
  pbl_test_assert_mem_eq(buf, data, sizeof(data));
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
}

PBL_TEST(fat, disk_full) {
  static uint8_t data[4096];
  struct pbl_fs_file file;
  ssize_t ret;

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/fill", PBL_FS_O_WRITE | PBL_FS_O_CREATE), 0);
  do {
    ret = pbl_fs_write(&file, data, sizeof(data));
  } while (ret == sizeof(data));
  pbl_test_assert(ret >= 0);
  pbl_test_assert_eq(pbl_fs_write(&file, data, sizeof(data)), -ENOSPC);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
  pbl_test_assert_eq(pbl_fs_unlink("/a/fill"), 0);
}

PBL_TEST(fat, statvfs) {
  struct pbl_fs_statvfs before;
  struct pbl_fs_statvfs after;
  static uint8_t data[8192];
  struct pbl_fs_file file;

  pbl_test_assert_eq(pbl_fs_statvfs("/a", &before), 0);
  pbl_test_assert(before.f_frsize >= SECTOR_SIZE);
  pbl_test_assert(before.f_blocks * before.f_frsize <= SECTOR_COUNT * SECTOR_SIZE);
  pbl_test_assert(before.f_blocks * before.f_frsize > SECTOR_COUNT * SECTOR_SIZE * 9U / 10U);

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/space", PBL_FS_O_WRITE | PBL_FS_O_CREATE), 0);
  pbl_test_assert_eq(pbl_fs_write(&file, data, sizeof(data)), sizeof(data));
  pbl_test_assert_eq(pbl_fs_close(&file), 0);

  pbl_test_assert_eq(pbl_fs_statvfs("/a/space", &after), 0);
  pbl_test_assert_eq(after.f_blocks, before.f_blocks);
  pbl_test_assert_eq((before.f_bfree - after.f_bfree) * before.f_frsize, sizeof(data));
}

PBL_TEST(fat, open_for_writing_is_exclusive) {
  struct pbl_fs_file file;
  struct pbl_fs_file other;

  prv_write_file("/a/busy", "x");
  pbl_test_assert_eq(pbl_fs_open(&file, "/a/busy", PBL_FS_O_WRITE), 0);
  pbl_test_assert_eq(pbl_fs_open(&other, "/a/busy", PBL_FS_O_READ), -EBUSY);
  pbl_test_assert_eq(pbl_fs_unlink("/a/busy"), -EBUSY);
  pbl_test_assert_eq(pbl_fs_rename("/a/busy", "/a/moved"), -EBUSY);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
  pbl_test_assert_eq(pbl_fs_unlink("/a/busy"), 0);
}

PBL_TEST(fat, replace) {
  struct pbl_fs_file file;

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/r", PBL_FS_O_REPLACE), -ENOENT);

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/r", PBL_FS_O_CREATE | PBL_FS_O_REPLACE), 0);
  pbl_test_assert_eq(pbl_fs_write(&file, "one", 3), 3);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
  prv_assert_file("/a/r", "one");

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/r", PBL_FS_O_REPLACE), 0);
  pbl_test_assert_eq(pbl_fs_size(&file), 0);
  pbl_test_assert_eq(pbl_fs_write(&file, "second", 6), 6);
  prv_assert_file("/a/r", "one");
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
  prv_assert_file("/a/r", "second");

  pbl_test_assert_eq(pbl_fs_open(&file, "/a/r", PBL_FS_O_REPLACE), 0);
  pbl_test_assert_eq(pbl_fs_write(&file, "dropped", 7), 7);
  pbl_test_assert_eq(pbl_fs_discard(&file), 0);
  prv_assert_file("/a/r", "second");
  pbl_test_assert_eq(pbl_fs_stat("/a/r~", &(struct pbl_fs_dirent){}), -ENOENT);
  pbl_test_assert_eq(pbl_fs_stat("/a/r~~", &(struct pbl_fs_dirent){}), -ENOENT);
}

PBL_TEST(fat, replace_not_taken_until_closed) {
  struct pbl_fs_file file;
  struct pbl_fs_file other;

  // As a reset would leave it: a first version still being written
  pbl_test_assert_eq(pbl_fs_open(&file, "/a/new", PBL_FS_O_CREATE | PBL_FS_O_REPLACE), 0);
  pbl_test_assert_eq(pbl_fs_write(&file, "hal", 3), 3);
  pbl_test_assert_eq(pbl_fs_sync(&file), 0);
  pbl_test_assert_eq(pbl_fs_open(&other, "/a/new", PBL_FS_O_READ), -ENOENT);
  pbl_test_assert_eq(pbl_fs_write(&file, "f", 1), 1);
  pbl_test_assert_eq(pbl_fs_close(&file), 0);
  prv_assert_file("/a/new", "half");

  prv_write_file("/a/part~~", "hal");
  pbl_test_assert_eq(pbl_fs_open(&other, "/a/part", PBL_FS_O_READ), -ENOENT);
}

PBL_TEST(fat, replace_completed_after_a_reset) {
  // Reset after removing the file, before renaming its replacement
  prv_write_file("/a/r~", "new");
  prv_assert_file("/a/r", "new");
  pbl_test_assert_eq(pbl_fs_stat("/a/r~", &(struct pbl_fs_dirent){}), -ENOENT);
}

PBL_TEST(fat, name_too_long) {
  char path[300];
  struct pbl_fs_file file;

  memcpy(path, "/a/", 3);
  memset(&path[3], 'n', sizeof(path) - 4U);
  path[sizeof(path) - 1U] = '\0';
  pbl_test_assert_eq(pbl_fs_open(&file, path, PBL_FS_O_WRITE | PBL_FS_O_CREATE), -ENAMETOOLONG);
}

PBL_TEST(fat, format) {
  struct pbl_fs_dirent entry;

  prv_write_file("/a/file", "x");
  pbl_test_assert_eq(pbl_fs_format("/a"), 0);
  pbl_test_assert_eq(pbl_fs_stat("/a/file", &entry), -ENOENT);
  prv_write_file("/a/file", "y");
  prv_assert_file("/a/file", "y");
}

PBL_TEST(fat, mkfs_mounted) {
  pbl_test_assert_eq(pbl_fs_fat_mkfs(&s_disk_a.disk, nullptr), -EBUSY);
}

PBL_TEST(fat, mount_without_file_system) {
  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_b), -ENODEV);
  pbl_test_assert_eq(pbl_fs_unmount(&s_mnt_b), -EINVAL);
}

PBL_TEST(fat, sector_size_not_supported) {
  static const uint8_t zero[SECTOR_SIZE];

  s_disk_b.sector_size = 4096U;
  pbl_test_assert_eq(pbl_fs_fat_mkfs(&s_disk_b.disk, nullptr), -ENOTSUP);
  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_b), -ENOTSUP);
  pbl_test_assert(memcmp(s_data_b[0], zero, sizeof(zero)) == 0);
}

PBL_TEST(fat, mount_twice) {
  struct pbl_fs_mount again = {
    .mnt_point = "/again",
    .ops = &pbl_fs_fat_ops,
    .fs_data = (void *)&s_disk_a.disk
  };

  pbl_test_assert_eq(pbl_fs_mount(&again), -EBUSY);
}

PBL_TEST(fat, two_volumes) {
  struct pbl_fs_dirent entry;

  pbl_test_assert_eq(pbl_fs_fat_mkfs(&s_disk_b.disk, nullptr), 0);
  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_b), 0);

  prv_write_file("/a/file", "on a");
  prv_write_file("/b/file", "on b");
  prv_assert_file("/a/file", "on a");
  prv_assert_file("/b/file", "on b");

  pbl_test_assert_eq(pbl_fs_rename("/a/file", "/b/moved"), -EXDEV);
  pbl_test_assert_eq(pbl_fs_unlink("/b/file"), 0);
  pbl_test_assert_eq(pbl_fs_stat("/a/file", &entry), 0);
}

PBL_TEST(fat, media_change_mounts_again) {
  struct pbl_fs_dirent entry;
  struct pbl_fs_file file;
  char c;

  prv_write_file("/a/old", "old");
  pbl_test_assert_eq(pbl_fs_open(&file, "/a/old", PBL_FS_O_READ), 0);

  // Another medium takes the place of the mounted one
  pbl_test_assert_eq(pbl_fs_fat_mkfs(&s_disk_b.disk, nullptr), 0);
  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_b), 0);
  prv_write_file("/b/new", "new");
  pbl_test_assert_eq(pbl_fs_unmount(&s_mnt_b), 0);
  memcpy(s_data_a, s_data_b, sizeof(s_data_a));
  pbl_disk_report_media(&s_disk_a.disk, true);

  pbl_test_assert(pbl_fs_read(&file, &c, 1U) < 0);
  (void)pbl_fs_close(&file);
  prv_assert_file("/a/new", "new");
  pbl_test_assert_eq(pbl_fs_stat("/a/old", &entry), -ENOENT);
}

PBL_TEST(fat, read_only) {
  struct pbl_fs_file file;

  prv_write_file("/a/file", "kept");
  pbl_test_assert_eq(pbl_fs_unmount(&s_mnt_a), 0);
  s_disk_a.read_only = true;

  pbl_test_assert_eq(pbl_fs_fat_mkfs(&s_disk_a.disk, nullptr), -EROFS);
  pbl_test_assert_eq(pbl_fs_mount(&s_mnt_a), 0);
  prv_assert_file("/a/file", "kept");
  pbl_test_assert_eq(pbl_fs_open(&file, "/a/file", PBL_FS_O_WRITE), -EROFS);
  pbl_test_assert_eq(pbl_fs_unlink("/a/file"), -EROFS);
}
