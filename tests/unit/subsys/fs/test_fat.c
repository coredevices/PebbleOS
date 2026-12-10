/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdbool.h>
#include <string.h>

#include <pbl/drivers/disk.h>
#include <pbl/fs/fat.h>
#include <pbl/fs/fs.h>

#include <clar.h>
#include <fake_pbl_malloc.h>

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

  cl_assert_equal_i(pbl_fs_open(&file, path, PBL_FS_O_WRITE | PBL_FS_O_CREATE), 0);
  cl_assert_equal_i(pbl_fs_write(&file, data, strlen(data)), strlen(data));
  cl_assert_equal_i(pbl_fs_close(&file), 0);
}

static void prv_assert_file(const char *path, const char *data) {
  struct pbl_fs_file file;
  char buf[64] = {0};

  cl_assert_equal_i(pbl_fs_open(&file, path, PBL_FS_O_READ), 0);
  cl_assert_equal_i(pbl_fs_size(&file), strlen(data));
  cl_assert_equal_i(pbl_fs_read(&file, buf, sizeof(buf) - 1U), strlen(data));
  cl_assert_equal_s(buf, data);
  cl_assert_equal_i(pbl_fs_close(&file), 0);
}

static bool prv_listed(const char *path, const char *name, enum pbl_fs_dir_entry_type type) {
  struct pbl_fs_dirent entry;
  struct pbl_fs_dir dir;
  bool found = false;

  cl_assert_equal_i(pbl_fs_opendir(&dir, path), 0);
  for (;;) {
    cl_assert_equal_i(pbl_fs_readdir(&dir, &entry), 0);
    if (entry.name[0] == '\0') {
      break;
    }
    if (strcmp(entry.name, name) == 0) {
      cl_assert_equal_i(entry.type, type);
      found = true;
    }
  }
  cl_assert_equal_i(pbl_fs_closedir(&dir), 0);

  return found;
}

// Setup
///////////////////////////////////////////////////////////////////////////////

void test_fat__initialize(void) {
  fake_pbl_malloc_clear_tracking();
  memset(s_data_a, 0, sizeof(s_data_a));
  memset(s_data_b, 0, sizeof(s_data_b));
  s_disk_a.read_only = false;
  s_disk_b.read_only = false;
  s_disk_b.sector_size = 0U;
  cl_assert_equal_i(pbl_device_init(&s_disk_a.disk.dev), 0);
  cl_assert_equal_i(pbl_device_init(&s_disk_b.disk.dev), 0);

  cl_assert_equal_i(pbl_fs_fat_mkfs(&s_disk_a.disk, "TEST"), 0);
  cl_assert_equal_i(pbl_fs_mount(&s_mnt_a), 0);
}

void test_fat__cleanup(void) {
  (void)pbl_fs_unmount(&s_mnt_a);
  (void)pbl_fs_unmount(&s_mnt_b);
  fake_pbl_malloc_check_net_allocs();
}

// Tests
///////////////////////////////////////////////////////////////////////////////

void test_fat__write_read(void) {
  struct pbl_fs_file file;
  char buf[16] = {0};

  prv_write_file("/a/hello.txt", "Hello, disk!");
  prv_assert_file("/a/hello.txt", "Hello, disk!");

  cl_assert_equal_i(pbl_fs_open(&file, "/a/hello.txt", PBL_FS_O_READ), 0);
  cl_assert_equal_i(pbl_fs_seek(&file, 7, PBL_FS_SEEK_SET), 7);
  cl_assert_equal_i(pbl_fs_tell(&file), 7);
  cl_assert_equal_i(pbl_fs_read(&file, buf, sizeof(buf)), 5);
  cl_assert_equal_s(buf, "disk!");
  cl_assert_equal_i(pbl_fs_read(&file, buf, sizeof(buf)), 0);
  cl_assert_equal_i(pbl_fs_seek(&file, -5, PBL_FS_SEEK_END), 7);
  cl_assert_equal_i(pbl_fs_seek(&file, 1, PBL_FS_SEEK_END), -EINVAL);
  cl_assert_equal_i(pbl_fs_close(&file), 0);
}

void test_fat__append(void) {
  struct pbl_fs_file file;

  prv_write_file("/a/log", "one");
  cl_assert_equal_i(pbl_fs_open(&file, "/a/log", PBL_FS_O_RDWR), 0);
  cl_assert_equal_i(pbl_fs_seek(&file, 0, PBL_FS_SEEK_END), 3);
  cl_assert_equal_i(pbl_fs_write(&file, ",two", 4), 4);
  cl_assert_equal_i(pbl_fs_sync(&file), 0);
  cl_assert_equal_i(pbl_fs_close(&file), 0);

  prv_assert_file("/a/log", "one,two");
}

void test_fat__open_missing(void) {
  struct pbl_fs_file file;

  cl_assert_equal_i(pbl_fs_open(&file, "/a/missing", PBL_FS_O_READ), -ENOENT);
  cl_assert_equal_i(pbl_fs_open(&file, "/a/no/such/dir", PBL_FS_O_WRITE | PBL_FS_O_CREATE),
                    -ENOENT);
}

void test_fat__long_names(void) {
  static const char name[] = "a file name longer than eight dot three.data";
  struct pbl_fs_dirent entry;

  prv_write_file("/a/a file name longer than eight dot three.data", "long");
  cl_assert(prv_listed("/a", name, PBL_FS_DIR_ENTRY_FILE));
  cl_assert_equal_i(pbl_fs_stat("/a/a file name longer than eight dot three.data", &entry), 0);
  cl_assert_equal_s(entry.name, name);
  cl_assert_equal_i(entry.size, 4);
}

void test_fat__directories(void) {
  struct pbl_fs_dirent entry;

  cl_assert_equal_i(pbl_fs_mkdir("/a/dir"), 0);
  cl_assert_equal_i(pbl_fs_mkdir("/a/dir"), -EEXIST);
  cl_assert_equal_i(pbl_fs_mkdir("/a/dir/sub"), 0);
  prv_write_file("/a/dir/sub/file", "deep");

  cl_assert_equal_i(pbl_fs_stat("/a/dir", &entry), 0);
  cl_assert_equal_i(entry.type, PBL_FS_DIR_ENTRY_DIR);
  cl_assert_equal_i(pbl_fs_stat("/a", &entry), 0);
  cl_assert_equal_i(entry.type, PBL_FS_DIR_ENTRY_DIR);

  cl_assert(prv_listed("/a", "dir", PBL_FS_DIR_ENTRY_DIR));
  cl_assert(prv_listed("/a/dir", "sub", PBL_FS_DIR_ENTRY_DIR));
  cl_assert(prv_listed("/a/dir/sub", "file", PBL_FS_DIR_ENTRY_FILE));
  prv_assert_file("/a/dir/sub/file", "deep");

  cl_assert_equal_i(pbl_fs_unlink("/a/dir/sub"), -EACCES);
  cl_assert_equal_i(pbl_fs_unlink("/a/dir/sub/file"), 0);
  cl_assert_equal_i(pbl_fs_unlink("/a/dir/sub"), 0);
  cl_assert(!prv_listed("/a/dir", "sub", PBL_FS_DIR_ENTRY_DIR));
}

void test_fat__unlink(void) {
  struct pbl_fs_dirent entry;

  prv_write_file("/a/gone", "x");
  cl_assert_equal_i(pbl_fs_unlink("/a/gone"), 0);
  cl_assert_equal_i(pbl_fs_stat("/a/gone", &entry), -ENOENT);
  cl_assert_equal_i(pbl_fs_unlink("/a/gone"), -ENOENT);
}

void test_fat__rename(void) {
  struct pbl_fs_dirent entry;

  prv_write_file("/a/old", "old");
  cl_assert_equal_i(pbl_fs_mkdir("/a/dir"), 0);
  cl_assert_equal_i(pbl_fs_rename("/a/old", "/a/dir/new"), 0);
  cl_assert_equal_i(pbl_fs_stat("/a/old", &entry), -ENOENT);
  prv_assert_file("/a/dir/new", "old");

  prv_write_file("/a/other", "other");
  cl_assert_equal_i(pbl_fs_rename("/a/other", "/a/dir/new"), 0);
  prv_assert_file("/a/dir/new", "other");
  cl_assert_equal_i(pbl_fs_stat("/a/other", &entry), -ENOENT);
}

void test_fat__truncate(void) {
  static const uint8_t zeros[7];
  struct pbl_fs_file file;
  uint8_t buf[16];

  cl_assert_equal_i(pbl_fs_open(&file, "/a/t", PBL_FS_O_RDWR | PBL_FS_O_CREATE), 0);
  cl_assert_equal_i(pbl_fs_write(&file, "abc", 3), 3);
  cl_assert_equal_i(pbl_fs_truncate(&file, 10), 0);
  cl_assert_equal_i(pbl_fs_size(&file), 10);
  cl_assert_equal_i(pbl_fs_tell(&file), 3);
  cl_assert_equal_i(pbl_fs_read(&file, buf, sizeof(buf)), 7);
  cl_assert_equal_m(buf, zeros, sizeof(zeros));

  cl_assert_equal_i(pbl_fs_truncate(&file, 2), 0);
  cl_assert_equal_i(pbl_fs_size(&file), 2);
  cl_assert_equal_i(pbl_fs_tell(&file), 2);
  cl_assert_equal_i(pbl_fs_close(&file), 0);

  prv_assert_file("/a/t", "ab");
}

void test_fat__seek_past_end(void) {
  static const uint8_t zeros[100];
  struct pbl_fs_file file;
  uint8_t buf[101];

  cl_assert_equal_i(pbl_fs_open(&file, "/a/sparse", PBL_FS_O_RDWR | PBL_FS_O_CREATE), 0);
  cl_assert_equal_i(pbl_fs_seek(&file, 100, PBL_FS_SEEK_SET), 100);
  cl_assert_equal_i(pbl_fs_write(&file, "x", 1), 1);
  cl_assert_equal_i(pbl_fs_size(&file), 101);
  cl_assert_equal_i(pbl_fs_seek(&file, 0, PBL_FS_SEEK_SET), 0);
  cl_assert_equal_i(pbl_fs_read(&file, buf, sizeof(buf)), 101);
  cl_assert_equal_m(buf, zeros, sizeof(zeros));
  cl_assert_equal_i(buf[100], 'x');
  cl_assert_equal_i(pbl_fs_close(&file), 0);
}

void test_fat__large_file(void) {
  static uint8_t data[20000];
  static uint8_t buf[sizeof(data)];
  struct pbl_fs_file file;

  for (size_t i = 0; i < sizeof(data); i++) {
    data[i] = (uint8_t)(i * 7U);
  }

  cl_assert_equal_i(pbl_fs_open(&file, "/a/large", PBL_FS_O_WRITE | PBL_FS_O_CREATE), 0);
  cl_assert_equal_i(pbl_fs_write(&file, data, sizeof(data)), sizeof(data));
  cl_assert_equal_i(pbl_fs_close(&file), 0);

  cl_assert_equal_i(pbl_fs_unmount(&s_mnt_a), 0);
  cl_assert_equal_i(pbl_fs_mount(&s_mnt_a), 0);

  cl_assert_equal_i(pbl_fs_open(&file, "/a/large", PBL_FS_O_READ), 0);
  cl_assert_equal_i(pbl_fs_read(&file, buf, sizeof(buf)), sizeof(buf));
  cl_assert_equal_m(buf, data, sizeof(data));
  cl_assert_equal_i(pbl_fs_close(&file), 0);
}

void test_fat__disk_full(void) {
  static uint8_t data[4096];
  struct pbl_fs_file file;
  ssize_t ret;

  cl_assert_equal_i(pbl_fs_open(&file, "/a/fill", PBL_FS_O_WRITE | PBL_FS_O_CREATE), 0);
  do {
    ret = pbl_fs_write(&file, data, sizeof(data));
  } while (ret == sizeof(data));
  cl_assert(ret >= 0);
  cl_assert_equal_i(pbl_fs_write(&file, data, sizeof(data)), -ENOSPC);
  cl_assert_equal_i(pbl_fs_close(&file), 0);
  cl_assert_equal_i(pbl_fs_unlink("/a/fill"), 0);
}

void test_fat__statvfs(void) {
  struct pbl_fs_statvfs before;
  struct pbl_fs_statvfs after;
  static uint8_t data[8192];
  struct pbl_fs_file file;

  cl_assert_equal_i(pbl_fs_statvfs("/a", &before), 0);
  cl_assert(before.f_frsize >= SECTOR_SIZE);
  cl_assert(before.f_blocks * before.f_frsize <= SECTOR_COUNT * SECTOR_SIZE);
  cl_assert(before.f_blocks * before.f_frsize > SECTOR_COUNT * SECTOR_SIZE * 9U / 10U);

  cl_assert_equal_i(pbl_fs_open(&file, "/a/space", PBL_FS_O_WRITE | PBL_FS_O_CREATE), 0);
  cl_assert_equal_i(pbl_fs_write(&file, data, sizeof(data)), sizeof(data));
  cl_assert_equal_i(pbl_fs_close(&file), 0);

  cl_assert_equal_i(pbl_fs_statvfs("/a/space", &after), 0);
  cl_assert_equal_i(after.f_blocks, before.f_blocks);
  cl_assert_equal_i((before.f_bfree - after.f_bfree) * before.f_frsize, sizeof(data));
}

void test_fat__open_for_writing_is_exclusive(void) {
  struct pbl_fs_file file;
  struct pbl_fs_file other;

  prv_write_file("/a/busy", "x");
  cl_assert_equal_i(pbl_fs_open(&file, "/a/busy", PBL_FS_O_WRITE), 0);
  cl_assert_equal_i(pbl_fs_open(&other, "/a/busy", PBL_FS_O_READ), -EBUSY);
  cl_assert_equal_i(pbl_fs_unlink("/a/busy"), -EBUSY);
  cl_assert_equal_i(pbl_fs_rename("/a/busy", "/a/moved"), -EBUSY);
  cl_assert_equal_i(pbl_fs_close(&file), 0);
  cl_assert_equal_i(pbl_fs_unlink("/a/busy"), 0);
}

void test_fat__replace_not_supported(void) {
  struct pbl_fs_file file;

  cl_assert_equal_i(pbl_fs_open(&file, "/a/r", PBL_FS_O_WRITE | PBL_FS_O_CREATE | PBL_FS_O_REPLACE),
                    -ENOTSUP);
}

void test_fat__name_too_long(void) {
  char path[300];
  struct pbl_fs_file file;

  memcpy(path, "/a/", 3);
  memset(&path[3], 'n', sizeof(path) - 4U);
  path[sizeof(path) - 1U] = '\0';
  cl_assert_equal_i(pbl_fs_open(&file, path, PBL_FS_O_WRITE | PBL_FS_O_CREATE), -ENAMETOOLONG);
}

void test_fat__format(void) {
  struct pbl_fs_dirent entry;

  prv_write_file("/a/file", "x");
  cl_assert_equal_i(pbl_fs_format("/a"), 0);
  cl_assert_equal_i(pbl_fs_stat("/a/file", &entry), -ENOENT);
  prv_write_file("/a/file", "y");
  prv_assert_file("/a/file", "y");
}

void test_fat__mkfs_mounted(void) {
  cl_assert_equal_i(pbl_fs_fat_mkfs(&s_disk_a.disk, nullptr), -EBUSY);
}

void test_fat__mount_without_file_system(void) {
  cl_assert_equal_i(pbl_fs_mount(&s_mnt_b), -ENODEV);
  cl_assert_equal_i(pbl_fs_unmount(&s_mnt_b), -EINVAL);
}

void test_fat__sector_size_not_supported(void) {
  static const uint8_t zero[SECTOR_SIZE];

  s_disk_b.sector_size = 4096U;
  cl_assert_equal_i(pbl_fs_fat_mkfs(&s_disk_b.disk, nullptr), -ENOTSUP);
  cl_assert_equal_i(pbl_fs_mount(&s_mnt_b), -ENOTSUP);
  cl_assert(memcmp(s_data_b[0], zero, sizeof(zero)) == 0);
}

void test_fat__mount_twice(void) {
  struct pbl_fs_mount again = {
    .mnt_point = "/again",
    .ops = &pbl_fs_fat_ops,
    .fs_data = (void *)&s_disk_a.disk
  };

  cl_assert_equal_i(pbl_fs_mount(&again), -EBUSY);
}

void test_fat__two_volumes(void) {
  struct pbl_fs_dirent entry;

  cl_assert_equal_i(pbl_fs_fat_mkfs(&s_disk_b.disk, nullptr), 0);
  cl_assert_equal_i(pbl_fs_mount(&s_mnt_b), 0);

  prv_write_file("/a/file", "on a");
  prv_write_file("/b/file", "on b");
  prv_assert_file("/a/file", "on a");
  prv_assert_file("/b/file", "on b");

  cl_assert_equal_i(pbl_fs_rename("/a/file", "/b/moved"), -EXDEV);
  cl_assert_equal_i(pbl_fs_unlink("/b/file"), 0);
  cl_assert_equal_i(pbl_fs_stat("/a/file", &entry), 0);
}

void test_fat__read_only(void) {
  struct pbl_fs_file file;

  prv_write_file("/a/file", "kept");
  cl_assert_equal_i(pbl_fs_unmount(&s_mnt_a), 0);
  s_disk_a.read_only = true;

  cl_assert_equal_i(pbl_fs_fat_mkfs(&s_disk_a.disk, nullptr), -EROFS);
  cl_assert_equal_i(pbl_fs_mount(&s_mnt_a), 0);
  prv_assert_file("/a/file", "kept");
  cl_assert_equal_i(pbl_fs_open(&file, "/a/file", PBL_FS_O_WRITE), -EROFS);
  cl_assert_equal_i(pbl_fs_unlink("/a/file"), -EROFS);
}
