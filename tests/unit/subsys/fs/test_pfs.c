/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/board/partitions.h>
#include <pbl/drivers/flash.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <fs/pfs/flash_translation.h>
#include <fs/pfs/pfs.h>
#include <pbl_test.h>

#define PFS_SECTOR_SIZE 4096

// a - 4K file full of 1's
static const char *const TEST_FILE_A_NAME = "a";
#define TEST_FILE_A_SIZE 4096
static char s_test_file_a[TEST_FILE_A_SIZE];

// b - 0K file for appending
static const char *const TEST_FILE_B_NAME = "b";
#define TEST_FILE_B_APPEND_SIZE 8000
static char s_test_file_b[TEST_FILE_B_APPEND_SIZE];

// c - space to perform non-append writes
static const char *const TEST_FILE_C_NAME = "c";
#define TEST_FILE_C_SIZE 9001 // it's over 9000!
static char s_test_file_c[TEST_FILE_C_SIZE];

static uint32_t num_pages(void) {
  return pfs_get_size() / PFS_SECTOR_SIZE;
}

PBL_TEST_SETUP(pfs) {
  fake_spi_flash_init(0, 0x1000000);
  pfs_init(false);
  pfs_format(true /* write erase headers */);

  // should have: this should be baked into an image.  Perhaps with a test run
  // that captures a gold flash image?
  int fd;

  memset(s_test_file_a, 0, sizeof(s_test_file_a));
  fd = pfs_open(TEST_FILE_A_NAME, OP_FLAG_WRITE, FILE_TYPE_STATIC, sizeof(s_test_file_a));
  pfs_write(fd, (uint8_t *)s_test_file_a, sizeof(s_test_file_a));
  pfs_close(fd);

  memset(s_test_file_b, 0, sizeof(s_test_file_b));
  fd = pfs_open(TEST_FILE_B_NAME, OP_FLAG_WRITE, FILE_TYPE_STATIC, sizeof(s_test_file_b));
  pfs_close(fd);

  fd = pfs_open(TEST_FILE_C_NAME, OP_FLAG_WRITE, FILE_TYPE_STATIC, sizeof(s_test_file_c));
  for (unsigned int i = 0; i < PBL_ARRAY_SIZE(s_test_file_c); ++i) {
    s_test_file_c[i] = 'c';
  }
  pfs_write(fd, (uint8_t *)s_test_file_c, sizeof(s_test_file_c));
  pfs_close(fd);
}

PBL_TEST_TEARDOWN(pfs) {
  fake_spi_flash_cleanup();
}

PBL_TEST(pfs, create) {
  char hello[] = {'h', 'e', 'l', 'l', 'o'};
  int fd_z = pfs_open("z", OP_FLAG_WRITE, FILE_TYPE_STATIC, sizeof(hello));
  pbl_test_assert(fd_z >= 0);
  int bytes_written = pfs_write(fd_z, (uint8_t *)hello, sizeof(hello));
  pbl_test_assert(bytes_written == sizeof(hello));
  pfs_close(fd_z);
}

extern void test_force_garbage_collection(uint16_t start_page);
extern uint16_t test_get_file_start_page(int fd);
PBL_TEST(pfs, garbage_collection) {
  char file_small[10];
  uint16_t start_page = 0;
  // create a sectors worth of files
  for (int i = 0; i < 16; i++) {
    snprintf(file_small, sizeof(file_small), "file%d", i);

    uint8_t buf[PFS_SECTOR_SIZE * 2];
    memset(&buf[0], i, sizeof(buf));
    int fd = pfs_open(file_small, OP_FLAG_WRITE, FILE_TYPE_STATIC, sizeof(buf));
    printf("fd=%d\n", fd);
    pbl_test_assert(fd >= 0);
    pbl_test_assert_eq(pfs_write(fd, &buf[0], sizeof(buf)), sizeof(buf));

    if (i == 0) {
      start_page = test_get_file_start_page(fd);
    }

    if ((i % 2) != 0) {
      pfs_close_and_remove(fd);
    } else {
      pfs_close(fd);
    }
  }

  // force garbage collection
  test_force_garbage_collection(start_page);

  // now make sure the files are still there!
  for (int i = 0; i < 16; i += 2) {
    snprintf(file_small, sizeof(file_small), "file%d", i);

    uint8_t buf[PFS_SECTOR_SIZE * 2];
    uint8_t bufcmp[PFS_SECTOR_SIZE * 2];

    memset(&bufcmp[0], i, sizeof(bufcmp));

    int fd = pfs_open(file_small, OP_FLAG_READ, FILE_TYPE_STATIC, sizeof(buf));
    pbl_test_assert(fd >= 0);
    pbl_test_assert_eq(pfs_read(fd, &buf[0], sizeof(buf)), sizeof(buf));
    pbl_test_assert(memcmp(buf, bufcmp, sizeof(buf)) == 0);
    pbl_test_assert_eq(pfs_close(fd), 0);
  }
}

PBL_TEST(pfs, garbage_collection_when_full) {
  char file_name[10];
  int num = 0;
  int fd;
  while (1) {
    snprintf(file_name, sizeof(file_name), "file%d", num++);
    fd = pfs_open(file_name, OP_FLAG_WRITE, FILE_TYPE_STATIC, sizeof(file_name));
    pbl_test_assert((fd >= 0) || (fd == -ENOSPC));
    if (fd == -ENOSPC) {
      break;
    }
    pbl_test_assert_eq(pfs_close(fd), 0);
  }

  // the file system is full, lets delete a file
  snprintf(file_name, sizeof(file_name), "file%d", num / 2);
  fd = pfs_open(file_name, OP_FLAG_READ, 0, 0);
  pbl_test_assert(fd >= 0);
  uint16_t target_start_page = test_get_file_start_page(fd);
  pfs_close_and_remove(fd);

  // lets force garbage collection on every sector
  test_force_garbage_collection(target_start_page);

  // now lets try to create a file
  fd = pfs_open(file_name, OP_FLAG_WRITE, FILE_TYPE_STATIC, sizeof(file_name));
  pbl_test_assert_eq(target_start_page, test_get_file_start_page(fd));
  pbl_test_assert(fd >= 0);
  pbl_test_assert_eq(pfs_close(fd), 0);
}

PBL_TEST(pfs, open) {
  int fd = pfs_open("dne", OP_FLAG_READ, 0, 0);
  pbl_test_assert(fd == -ENOENT);

  fd = pfs_open("dne", OP_FLAG_OVERWRITE, FILE_TYPE_STATIC, 0);
  pbl_test_assert(fd == -ENOENT);

  char name[] = "a";
  int fds[100]; // arbitrarily large # of FDs
  int i;
  for (i = 0; i < (int)(sizeof(fds) / sizeof(fds[0])) - 1; i++) {
    fds[i] = pfs_open(name, OP_FLAG_WRITE, FILE_TYPE_STATIC, 10);
    name[0]++;
    if (fds[i] < 0) {
      break;
    }
  }
  pbl_test_assert(fds[i] == -EMFILE);
  for (int j = 0; j < i; j++) {
    pbl_test_assert(pfs_close(fds[j]) == 0);
  }

  fd = pfs_open("newfile", OP_FLAG_WRITE, FILE_TYPE_STATIC, 10);
  pbl_test_assert(fd >= 0);
  pfs_close(fd);

  int fd2 = pfs_open("newfile", OP_FLAG_READ, 0, 0);
  pbl_test_assert((fd2 >= 0) && (fd == fd2)); // should have a cache hit
  pfs_close(fd2);

  fd = pfs_open("toobig", OP_FLAG_WRITE, FILE_TYPE_STATIC, 256 * 1024 * 1024);
  pbl_test_assert(fd == -ENOSPC);

  fd = pfs_open("toobig", OP_FLAG_READ, 0, 0);
  pbl_test_assert(fd == -ENOENT);

  fd = pfs_open(nullptr, OP_FLAG_READ, 0, 0);
  pbl_test_assert(fd == -EINVAL);

  fd = pfs_open("newfile2", OP_FLAG_WRITE, FILE_TYPE_STATIC, 8000);
  pbl_test_assert(fd >= 0);
  pbl_test_assert(pfs_close(fd) == 0);
}

PBL_TEST(pfs, page_lookup_cache) {
  // create fragmentation in the filesystem
  char file_small[10];

  char buf_small[50];
  for (int i = 0; i < num_pages(); i++) {
    snprintf(file_small, sizeof(file_small), "file%d", i);
    snprintf(buf_small, sizeof(buf_small), "This is small buf_small %d!", i);
    int len = strlen(buf_small);
    int fd = pfs_open(file_small, OP_FLAG_WRITE, FILE_TYPE_STATIC, len);
    pbl_test_assert(fd >= 0);
    pbl_test_assert(pfs_write(fd, (uint8_t *)buf_small, len) == len);
    pbl_test_assert(pfs_close(fd) == 0);
    // delete every few files and a bunch of pages near the end
    if (((i & 0x1) == 0) || ((i > ((num_pages() * 7) / 10)) && (i < ((num_pages() * 8) / 10)))) {
      pbl_test_assert(pfs_remove(file_small) == 0);
    }
  }

  // We limit this number because we would overflow our uint8_t.
  const int num_regions = PBL_MIN(UINT8_MAX, (num_pages() * 5) / 10);
  int fd = pfs_open("page_lookup", OP_FLAG_WRITE, FILE_TYPE_STATIC, PFS_SECTOR_SIZE * num_regions);
  pbl_test_assert(fd >= 0);

  char buf[PFS_SECTOR_SIZE];
  for (int i = 0; i < num_regions; i++) {
    memset(buf, 0xff - i, sizeof(buf));
    pbl_test_assert_eq(pfs_write(fd, (uint8_t *)&buf[0], sizeof(buf)), sizeof(buf));
  }
  pfs_close(fd);
  fd = pfs_open("page_lookup", OP_FLAG_READ | OP_FLAG_USE_PAGE_CACHE, FILE_TYPE_STATIC, 0);
  pbl_test_assert(fd >= 0);

  for (int i = 0; i < num_regions; i++) {
    pbl_test_assert_eq(pfs_seek(fd, i * sizeof(buf), FSeekSet), i * sizeof(buf));
    uint8_t read_byte;
    for (int j = 0; j < 16; j++) {
      pbl_test_assert_eq(pfs_read(fd, &read_byte, sizeof(read_byte)), sizeof(read_byte));
      pbl_test_assert_eq(read_byte, 0xff - i);
    }
  }

  pfs_close(fd);
}

PBL_TEST(pfs, write) {
  int rv = pfs_write(-1, nullptr, 0);
  pbl_test_assert(rv == -EINVAL);

  rv = pfs_write(1000000, nullptr, 0);
  pbl_test_assert(rv == -EINVAL);

  rv = pfs_write(0, nullptr, 0);
  pbl_test_assert(rv == -EINVAL);

  uint8_t buf[10];
  int fd = pfs_open("newfile", OP_FLAG_WRITE | OP_FLAG_READ, FILE_TYPE_STATIC, sizeof(buf));
  for (int i = 0; i < sizeof(buf); i++) {
    buf[i] = i;
  }
  rv = pfs_write(fd, nullptr, sizeof(buf));
  pbl_test_assert(rv == -EINVAL);
  rv = pfs_write(fd, buf, sizeof(buf) / 2);
  int off = sizeof(buf) / 2;
  rv = pfs_write(fd, &buf[off], sizeof(buf) - off);
  pbl_test_assert(rv == (sizeof(buf) - off));

  rv = pfs_seek(fd, 0, FSeekSet);
  pbl_test_assert(rv == 0);
  memset(buf, 0x00, sizeof(buf));
  uint8_t bigbuf[11];
  rv = pfs_write(fd, bigbuf, sizeof(bigbuf));
  pbl_test_assert(rv == -EFBIG);

  rv = pfs_read(fd, buf, sizeof(buf));
  pbl_test_assert(rv == sizeof(buf));
  for (int i = 0; i < sizeof(buf); i++) {
    pbl_test_assert(buf[i] == i);
  }
  pfs_close(fd);

  fd = pfs_open("newfile", OP_FLAG_READ, 0, 0);
  rv = pfs_write(fd, buf, sizeof(buf));
  pbl_test_assert(rv == -EINVAL);
}

PBL_TEST(pfs, overwrite) {
  const char *file = "testfile";
  const char *string = "original file!";
  const char *overwrite_string = "overwrite file!";
  int rv;

  int fd = pfs_open(file, OP_FLAG_WRITE, FILE_TYPE_STATIC, strlen(string));
  pbl_test_assert(fd >= 0);
  rv = pfs_write(fd, (uint8_t *)string, strlen(string));
  pbl_test_assert_eq(rv, strlen(string));

  int tmp_fd = pfs_open(file, OP_FLAG_OVERWRITE, FILE_TYPE_STATIC, strlen(overwrite_string));
  pbl_test_assert(fd >= 0);
  pfs_init(false); // simulate a reboot

  uint8_t read_buf[strlen(string)];
  fd = pfs_open(file, OP_FLAG_READ, 0, 0);
  pbl_test_assert(fd >= 0);
  rv = pfs_read(fd, &read_buf[0], strlen(string));
  pbl_test_assert_eq(rv, strlen(string));
  pbl_test_assert(memcmp(string, read_buf, strlen(string)) == 0);
  pfs_close(fd);

  tmp_fd = pfs_open(file, OP_FLAG_OVERWRITE, FILE_TYPE_STATIC, strlen(overwrite_string));
  pbl_test_assert(tmp_fd >= 0);
  rv = pfs_write(tmp_fd, (uint8_t *)overwrite_string, strlen(overwrite_string));
  pbl_test_assert_eq(rv, strlen(overwrite_string));
  pbl_test_assert_eq(pfs_close(tmp_fd), 0);

  uint8_t new_buf[strlen(overwrite_string)];
  fd = pfs_open(file, OP_FLAG_READ, 0, 0);
  pbl_test_assert(fd >= 0);
  rv = pfs_read(fd, &new_buf[0], strlen(overwrite_string));
  pbl_test_assert_eq(rv, strlen(overwrite_string));
  pbl_test_assert(memcmp(overwrite_string, new_buf, strlen(overwrite_string)) == 0);
  pfs_close(fd);
}

PBL_TEST(pfs, seek) {
  int len = 10;
  int fd = pfs_open("newfile", OP_FLAG_WRITE, FILE_TYPE_STATIC, len);
  pbl_test_assert(fd >= 0);

  int rv = pfs_seek(fd, len, FSeekSet);
  pbl_test_assert(rv == len);
  rv = pfs_seek(fd, 0, FSeekCur);
  pbl_test_assert(rv == len);

  rv = pfs_seek(fd, -5, FSeekCur);
  pbl_test_assert(rv == (len - 5));

  rv = pfs_seek(fd, -6, FSeekCur);
  pbl_test_assert(rv == -EINVAL);
  rv = pfs_seek(fd, 0, FSeekSet);
  pbl_test_assert(rv == 0);
  rv = pfs_seek(fd, len + 1, FSeekCur);
  pbl_test_assert(rv == -EINVAL);

  rv = pfs_seek(fd, len + 1, FSeekSet);
  pbl_test_assert(rv == -EINVAL);
  rv = pfs_seek(fd, -1, FSeekSet);
  pbl_test_assert(rv == -EINVAL);
}

PBL_TEST(pfs, seek_walks_forward_from_current_page) {
  const int num_file_pages = 32;
  const int file_size = num_file_pages * 4000;
  const int stride = 64;

  uint8_t *data = malloc(file_size);
  for (int i = 0; i < file_size; i++) {
    data[i] = (uint8_t)(i * 7 + (i >> 8));
  }

  int fd = pfs_open("big", OP_FLAG_WRITE, FILE_TYPE_STATIC, file_size);
  pbl_test_assert(fd >= 0);
  pbl_test_assert_eq(pfs_write(fd, data, file_size), file_size);
  pbl_test_assert_eq(pfs_close(fd), 0);

  fd = pfs_open("big", OP_FLAG_READ | OP_FLAG_WRITE, FILE_TYPE_STATIC, 0);
  pbl_test_assert(fd >= 0);

  const uint32_t reads_before = fake_flash_read_count();
  int steps = 0;
  for (int off = 0; off + 4 <= file_size; off += stride) {
    uint8_t buf[4];
    pbl_test_assert_eq(pfs_seek(fd, off, FSeekSet), off);
    pbl_test_assert_eq(pfs_read(fd, buf, sizeof(buf)), sizeof(buf));
    pbl_test_assert_mem_eq(buf, &data[off], sizeof(buf));
    steps++;
  }
  pbl_test_assert(fake_flash_read_count() - reads_before <= 2 * (steps + num_file_pages));

  const int write_off = file_size / 2 + 4090;
  const uint8_t patch[16] = {};
  memcpy(&data[write_off], patch, sizeof(patch));
  pbl_test_assert_eq(pfs_seek(fd, write_off - 3000, FSeekSet), write_off - 3000);
  uint8_t byte;
  pbl_test_assert_eq(pfs_read(fd, &byte, 1), 1);
  pbl_test_assert_eq(pfs_seek(fd, write_off, FSeekSet), write_off);
  pbl_test_assert_eq(pfs_write(fd, patch, sizeof(patch)), sizeof(patch));

  uint8_t *readback = malloc(file_size);
  for (int off = file_size - 4096; off >= 0; off -= 4096) {
    pbl_test_assert_eq(pfs_seek(fd, off, FSeekSet), off);
    pbl_test_assert_eq(pfs_read(fd, &readback[off], 4096), 4096);
  }
  pbl_test_assert_eq(pfs_seek(fd, 0, FSeekSet), 0);
  pbl_test_assert_eq(pfs_read(fd, readback, file_size % 4096), file_size % 4096);
  pbl_test_assert_mem_eq(readback, data, file_size);

  pbl_test_assert_eq(pfs_close(fd), 0);
  free(readback);
  free(data);
}

PBL_TEST(pfs, read) {
  const int rd_len = 10;

  int rv = pfs_read(-1, nullptr, rd_len);
  pbl_test_assert(rv == -EINVAL);

  rv = pfs_read(0, nullptr, rd_len);
  pbl_test_assert(rv == -EINVAL);

  int fd = pfs_open("newfile", OP_FLAG_WRITE, FILE_TYPE_STATIC, rd_len);
  pbl_test_assert(fd >= 0);
  uint8_t buf[rd_len];
  rv = pfs_read(fd, buf, rd_len);
  pbl_test_assert(rv == -EINVAL);
  pfs_close(fd);

  fd = pfs_open("newfile", OP_FLAG_READ, 0, 0);
  rv = pfs_read(fd, buf, rd_len);
  pbl_test_assert(rv == rd_len);
  rv = pfs_read(fd, buf, 1);
  pbl_test_assert(rv == -ERANGE);
  rv = pfs_seek(fd, 0, FSeekSet);
  pbl_test_assert(rv == 0);
  rv = pfs_read(fd, nullptr, rd_len);
  pbl_test_assert(rv == -EINVAL);
  rv = pfs_read(fd, buf, rd_len + 1);
  pbl_test_assert(rv == -ERANGE);
}

PBL_TEST(pfs, close) {
  // shouldn't be able to close fds that are not open
  int rv = pfs_close(-1);
  pbl_test_assert(rv == -EINVAL);
  rv = pfs_close(0);
  pbl_test_assert(rv == -EINVAL);
  rv = pfs_close(1000000);
  pbl_test_assert(rv == -EINVAL);

  int fd = pfs_open("file", OP_FLAG_WRITE, FILE_TYPE_STATIC, 10);
  pbl_test_assert(fd >= 0);
  rv = pfs_close(fd);
  pbl_test_assert(rv == 0);
  rv = pfs_close(fd); // should not be able to double close an fd
  pbl_test_assert(rv == -EINVAL);
}

PBL_TEST(pfs, remove) {
  pbl_test_assert(pfs_remove(nullptr) == -EINVAL);

  char *fname = "abc";
  int fd = pfs_open(fname, OP_FLAG_WRITE, FILE_TYPE_STATIC, 10 * 1024);
  pbl_test_assert(fd >= 0);
  pbl_test_assert(pfs_close(fd) == 0);
  pbl_test_assert(pfs_remove(fname) == 0);

  pbl_test_assert(pfs_remove(fname) == -ENOENT);
  pbl_test_assert(pfs_open(fname, OP_FLAG_READ, 0, 0) == -ENOENT);
}

#define NUM_ENTRIES 3
PBL_TEST(pfs, close_and_remove) {
  pbl_test_assert(pfs_close_and_remove(-1) == -EINVAL);
  // there shouldn't be any fd open at this point
  pbl_test_assert(pfs_close_and_remove(2) == -EINVAL);

  int fd[NUM_ENTRIES];
  char *fname[NUM_ENTRIES] = {"a", "b", "c"};

  // create several files
  for (int i = 0; i < NUM_ENTRIES; i++) {
    fd[i] = pfs_open(fname[i], OP_FLAG_WRITE, FILE_TYPE_STATIC, 3 * 4096);
    pbl_test_assert(fd[i] >= 0);
  }

  // test close and remove
  for (int i = (NUM_ENTRIES - 1); i >= 0; i--) {
    pbl_test_assert_eq(pfs_close_and_remove(fd[i]), 0);
  }

  // now make sure none of the files exist
  for (int i = 0; i < NUM_ENTRIES; i++) {
    int temp_fd = pfs_open(fname[i], OP_FLAG_READ, 0, 0);
    pbl_test_assert(temp_fd == -ENOENT);
  }
}

PBL_TEST(pfs, discontiguous_page_test) {
  pfs_format(false /* write erase headers */); // start with an empty flash
  pfs_init(false);

  char file_small[10], file_large[10];

  char buf[50];
  for (int i = 0; i < num_pages(); i++) {
    snprintf(file_small, sizeof(file_small), "file%d", i);
    snprintf(buf, sizeof(buf), "This is small buf %d!", i);
    int len = strlen(buf);
    int fd = pfs_open(file_small, OP_FLAG_WRITE, FILE_TYPE_STATIC, len);
    pbl_test_assert(fd >= 0);
    pbl_test_assert(pfs_write(fd, (uint8_t *)buf, len) == len);
    pbl_test_assert(pfs_close(fd) == 0);
    if ((i % 2) == 0) {
      pbl_test_assert(pfs_remove(file_small) == 0);
    }
  }

  // now write two large files that are interleaved between sectors
  // was negative
  int bytes_available = (num_pages() / 2) * 4000;
  int large_file_size = bytes_available / 2;

  printf("Space Avail = %d\n", bytes_available);

  uint8_t *bigbuf = (uint8_t *)calloc(large_file_size, 1);
  uint16_t curr = 0;
  for (int i = 0; i < 2; i++) {
    snprintf(file_large, sizeof(file_large), "large%d", i);
    for (int i = 0; i < large_file_size / 4; i++) {
      *(((uint32_t *)((uint8_t *)bigbuf)) + i) = curr | ((uint32_t)curr << 16);
      curr++;
    }

    int fd = pfs_open(file_large, OP_FLAG_WRITE, FILE_TYPE_STATIC, large_file_size);
    printf("the fd is: %d\n", fd);
    pbl_test_assert(fd >= 0);
    pbl_test_assert(pfs_write(fd, bigbuf, large_file_size) == large_file_size);
    pbl_test_assert(pfs_close(fd) == 0);
  }
  free(bigbuf);

  // now read back the large files
  curr = 0;
  for (int i = 0; i < 2; i++) {
    snprintf(file_large, sizeof(file_large), "large%d", i);
    int fd = pfs_open(file_large, OP_FLAG_READ, 0, 0);
    pbl_test_assert(fd >= 0);
    size_t sz = pfs_get_file_size(fd);
    pbl_test_assert(sz == large_file_size);

    uint8_t *b = calloc(sz, 1);
    pbl_test_assert(pfs_read(fd, b, sz) == sz);

    for (int j = 0; j < large_file_size / 4; j++) {
      uint32_t *val = ((uint32_t *)((uint8_t *)b)) + j;
      pbl_test_assert(*val == (curr | ((uint32_t)curr << 16)));
      curr++;
    }

    pbl_test_assert(pfs_close(fd) == 0);
    free(b);
  }
}

PBL_TEST(pfs, file_span_regions) {
  pfs_format(false /* write erase headers */); // start with an empty flash
  pfs_init(false);

  char name[128];
  snprintf(name, sizeof(name), "bigfile");

  // Fill up entire memory section, subtract 32768 for header space.
  int fd = pfs_open(name, OP_FLAG_WRITE, FILE_TYPE_STATIC, pfs_get_size() - (num_pages() * 128));

  printf("%d\n", pfs_get_size() - 1024);

  pbl_test_assert(fd >= 0);
  pbl_test_assert(pfs_close(fd) == 0);
  pbl_test_assert(pfs_remove(name) == 0);
}

PBL_TEST(pfs, active_regions) {
  pfs_format(false);
  pbl_test_assert(!pfs_active_in_region(0, pfs_get_size()));

  // erase every page and make sure pfs is active
  pfs_format(true);
  pbl_test_assert(pfs_active_in_region(0, pfs_get_size()));

  // write something on every page and make sure pfs is active
  char file_name[10];
  for (int i = 0; i < num_pages(); i++) {
    snprintf(file_name, sizeof(file_name), "file%d", i);
    int fd = pfs_open(file_name, OP_FLAG_WRITE, FILE_TYPE_STATIC, 10);
    pbl_test_assert(fd >= 0);
    pbl_test_assert(pfs_close(fd) == 0);
  }

  pbl_test_assert(pfs_active_in_region(0, pfs_get_size()));

  // delete every page and make sure pfs is active
  for (int i = 0; i < num_pages(); i++) {
    snprintf(file_name, sizeof(file_name), "file%d", i);
    pbl_test_assert(pfs_remove(file_name) == 0);
  }
  pbl_test_assert(pfs_active_in_region(0, pfs_get_size()));

  // continuation page on region and make sure pfs is active
  pfs_format(true);
  int fd = pfs_open("testfile", OP_FLAG_WRITE, FILE_TYPE_STATIC, 68000);
  pbl_test_assert(fd >= 0);
  pbl_test_assert(pfs_close(fd) == 0);
  pbl_test_assert(pfs_active_in_region(32000, 68000));
}

int run_full_flash_region_test(void) {
  char name[128];

  // assumes # pages is a multiple of 2; the values wrap around
  uint32_t st_val = 0;
  const int f_size = (((PFS_SECTOR_SIZE * 2) - 400) / sizeof(st_val)) * sizeof(st_val);
  int num_vals = f_size / sizeof(st_val);

  int idx = 0;
  int fd, rv;

  while (true) {
    snprintf(name, sizeof(name), "file%d", idx);
    if ((fd = pfs_open(name, OP_FLAG_WRITE, FILE_TYPE_STATIC, f_size)) < 0) {
      break;
    }
    for (int i = 0; i < num_vals; i++) {
      st_val = st_val + i;
      rv = pfs_write(fd, (uint8_t *)&st_val, sizeof(st_val));
      pbl_test_assert_eq(rv, sizeof(st_val));
    }
    pfs_close(fd);
    idx++;
  }

  pbl_test_assert_eq(fd, -ENOSPC);

  // read back files to make sure they are all correct
  st_val = 0;
  for (int i = 0; i < idx; i++) {
    snprintf(name, sizeof(name), "file%d", i);
    if ((fd = pfs_open(name, OP_FLAG_READ, FILE_TYPE_STATIC, f_size)) < 0) {
      break;
    }
    for (int j = 0; j < num_vals; j++) {
      st_val = st_val + j;
      uint32_t out_val;
      rv = pfs_read(fd, (uint8_t *)&out_val, sizeof(out_val));
      pbl_test_assert_eq(rv, sizeof(st_val));
      pbl_test_assert(out_val == st_val);
    }
    pfs_close(fd);
  }

  return (idx);
}

PBL_TEST(pfs, out_of_space) {
  pfs_format(false /* write erase headers */); // start with an empty flash
  pfs_init(false);

  // Every fill lays the files out the same way, so a few cover a fresh
  // flash, reused pages and both with and without a reboot in between.
  int num_iters = 4;

  for (int i = 0; i < num_iters; i++) {
    int files_written = run_full_flash_region_test();
    if ((i % 2) == 0) {
      pfs_init(true); // simulate a reboot
    }
    // delete all files
    for (int i = (files_written - 1); i >= 0; i--) {
      char name[128];
      snprintf(name, sizeof(name), "file%d", i);
      pbl_test_assert_eq(pfs_remove(name), 0);
    }
  }
}

PBL_TEST(pfs, active_in_region) {
  pbl_test_assert(pfs_active_in_region(0, pfs_get_size()));
}

PBL_TEST(pfs, get_size) {
  pbl_test_assert(pfs_get_size() == (ftl_get_size() - SECTOR_SIZE_BYTES));
}

extern int test_scan_for_last_written(void);
PBL_TEST(pfs, last_written_page) {
  pfs_format(true);
  pfs_init(false);

  // we just formatted so we shouldn't have a last written page
  pbl_test_assert(test_scan_for_last_written() < 0);

  // set up an environment that forces some garbage collection
  for (int i = 0; i < num_pages(); i++) {
    char name[10];
    snprintf(name, sizeof(name), "test%d", i);
    int fd = pfs_open(name, OP_FLAG_WRITE, FILE_TYPE_STATIC, 10);

    pbl_test_assert(fd >= 0);
    if (((i % 2) == 0) || i > ((num_pages() * 2) / 10)) {
      pbl_test_assert(pfs_close_and_remove(fd) >= 0);
    } else {
      pfs_close(fd);
    }

    pbl_test_assert(test_scan_for_last_written() >= 0);
  }

  uint32_t size = ((num_pages() * 8) / 10) * PFS_SECTOR_SIZE;
  int fd = pfs_open("test", OP_FLAG_WRITE, FILE_TYPE_STATIC, size);
  pbl_test_assert(fd >= 0);

  pbl_test_assert(test_scan_for_last_written() >= 0);
}

extern void test_force_reboot_during_garbage_collection(uint16_t start_page);
extern void pfs_reset_all_state(void);
PBL_TEST(pfs, reboot_during_gc) {
  pfs_format(true);
  pfs_reset_all_state();
  pfs_init(false);

  const int pages_to_write = 16;

  char file_small[10];
  uint16_t start_page;

  for (int i = 0; i < pages_to_write; i++) {
    snprintf(file_small, sizeof(file_small), "file%d", i);

    uint8_t buf[PFS_SECTOR_SIZE * 2];
    memset(&buf[0], i, sizeof(buf));
    int fd = pfs_open(file_small, OP_FLAG_WRITE, FILE_TYPE_STATIC, sizeof(buf));
    pbl_test_assert(fd >= 0);
    pbl_test_assert_eq(pfs_write(fd, &buf[0], sizeof(buf)), sizeof(buf));

    if (i == 0) {
      start_page = test_get_file_start_page(fd);
    }

    if ((i % 2) != 0) {
      pfs_close_and_remove(fd);
    } else {
      pfs_close(fd);
    }
  }

  // force partial garbage collection
  test_force_reboot_during_garbage_collection(start_page);

  // reset our state variables, there should be no files found
  pfs_reset_all_state();
  for (int i = 0; i < pages_to_write; i++) {
    snprintf(file_small, sizeof(file_small), "file%d", i);
    int fd = pfs_open(file_small, OP_FLAG_READ, FILE_TYPE_STATIC, 0);
    pbl_test_assert(fd < 0);
  }

  // simulate a reboot, all files should now appear because the GC completes
  pfs_init(false);

  // now make sure the files are still there!
  for (int i = 0; i < pages_to_write; i += 2) {
    snprintf(file_small, sizeof(file_small), "file%d", i);

    uint8_t buf[PFS_SECTOR_SIZE * 2];
    uint8_t bufcmp[PFS_SECTOR_SIZE * 2];

    memset(&bufcmp[0], i, sizeof(bufcmp));

    int fd = pfs_open(file_small, OP_FLAG_READ, FILE_TYPE_STATIC, 0);
    pbl_test_assert(fd >= 0);
    pbl_test_assert_eq(pfs_read(fd, &buf[0], sizeof(buf)), sizeof(buf));
    pbl_test_assert(memcmp(buf, bufcmp, sizeof(buf)) == 0);
    pbl_test_assert_eq(pfs_close(fd), 0);
  }
}

extern void ftl_force_version(int version_idx);
PBL_TEST(pfs, init_fails_if_region_erase_fails) {
  // An empty flash with no region added yet, so that pfs_init() erases and adds the region
  ftl_force_version(0);
  fake_spi_flash_erase();

  fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_ERASE, 0, UINT32_MAX, -EIO);
  pbl_test_assert_eq(pfs_init(false), -EIO);

  fake_spi_flash_set_failure(0, 0, 0, 0);
  pbl_test_assert_eq(pfs_init(false), 0);
  pbl_test_assert(pfs_get_size() > 0);
}

PBL_TEST(pfs, gc_restore_failure_panics) {
  const int num_files = 16;
  char name[10];
  uint8_t buf[PFS_SECTOR_SIZE * 2];
  uint16_t start_page = 0;

  for (int i = 0; i < num_files; i++) {
    snprintf(name, sizeof(name), "file%d", i);
    memset(buf, i, sizeof(buf));
    int fd = pfs_open(name, OP_FLAG_WRITE, FILE_TYPE_STATIC, sizeof(buf));
    pbl_test_assert(fd >= 0);
    pbl_test_assert_eq(pfs_write(fd, buf, sizeof(buf)), sizeof(buf));

    if (i == 0) {
      start_page = test_get_file_start_page(fd);
    }

    if ((i % 2) != 0) {
      pfs_close_and_remove(fd);
    } else {
      pfs_close(fd);
    }
  }

  // Fail the writes that restore the collected sector, once it is erased
  const uint32_t sector_addr =
      PART_FILESYSTEM_OFFSET +
      ((start_page * PFS_SECTOR_SIZE) / SECTOR_SIZE_BYTES) * SECTOR_SIZE_BYTES;
  fake_spi_flash_set_failure(FAKE_SPI_FLASH_OP_WRITE, sector_addr, sector_addr + SECTOR_SIZE_BYTES,
                             -EIO);
  pbl_test_assert_panic(test_force_garbage_collection(start_page));
  fake_spi_flash_set_failure(0, 0, 0, 0);

  // The next boot restores the sector from the GC file
  pfs_reset_all_state();
  pbl_test_assert_eq(pfs_init(false), 0);

  for (int i = 0; i < num_files; i += 2) {
    uint8_t bufcmp[PFS_SECTOR_SIZE * 2];

    snprintf(name, sizeof(name), "file%d", i);
    memset(bufcmp, i, sizeof(bufcmp));
    int fd = pfs_open(name, OP_FLAG_READ, FILE_TYPE_STATIC, 0);
    pbl_test_assert(fd >= 0);
    pbl_test_assert_eq(pfs_read(fd, buf, sizeof(buf)), sizeof(buf));
    pbl_test_assert(memcmp(buf, bufcmp, sizeof(buf)) == 0);
    pbl_test_assert_eq(pfs_close(fd), 0);
  }
}

static bool prv_filename_filter_a_prefix_cb(const char *name) {
  return (strncmp(name, "a_", 2) == 0);
}

static bool prv_find_name(ListNode *node, void *data) {
  PFSFileListEntry *entry = (PFSFileListEntry *)node;
  return (strcmp(entry->name, (char *)data) == 0);
}

PBL_TEST(pfs, file_list) {
  pfs_format(true);
  pfs_init(false);

  // Create some files
  int fd;
  fd = pfs_open("a_test_0", OP_FLAG_WRITE, FILE_TYPE_STATIC, 10);
  pbl_test_assert(fd >= 0);
  fd = pfs_open("a_test_1", OP_FLAG_WRITE, FILE_TYPE_STATIC, 10);
  pbl_test_assert(fd >= 0);
  fd = pfs_open("b_test_0", OP_FLAG_WRITE, FILE_TYPE_STATIC, 10);
  pbl_test_assert(fd >= 0);
  fd = pfs_open("b_test_1", OP_FLAG_WRITE, FILE_TYPE_STATIC, 10);
  pbl_test_assert(fd >= 0);

  // Get a directory listing with no filtering
  PFSFileListEntry *dir_list;
  dir_list = pfs_create_file_list(nullptr);

  // Should have 4 entries in it
  pbl_test_assert_eq(list_count(&dir_list->list_node), 4);
  pbl_test_assert(list_find(&dir_list->list_node, prv_find_name, "a_test_0"));
  pbl_test_assert(list_find(&dir_list->list_node, prv_find_name, "a_test_1"));
  pbl_test_assert(list_find(&dir_list->list_node, prv_find_name, "b_test_0"));
  pbl_test_assert(list_find(&dir_list->list_node, prv_find_name, "b_test_1"));
  pfs_delete_file_list(dir_list);

  // Do another search using a filter
  dir_list = pfs_create_file_list(prv_filename_filter_a_prefix_cb);

  // Should have 2 entries in it
  pbl_test_assert_eq(list_count(&dir_list->list_node), 2);
  pbl_test_assert(list_find(&dir_list->list_node, prv_find_name, "a_test_0"));
  pbl_test_assert(list_find(&dir_list->list_node, prv_find_name, "a_test_1"));
  pfs_delete_file_list(dir_list);
}

static bool prv_file_exists(char *name) {
  int fd = pfs_open(name, OP_FLAG_READ, FILE_TYPE_STATIC, 0);
  if (fd < 0) {
    return false;
  }
  pfs_close(fd);
  return true;
}

PBL_TEST(pfs, stat) {
  size_t size = 0;
  pbl_test_assert_eq(pfs_stat("st", &size), -ENOENT);

  int fd = pfs_open("st", OP_FLAG_WRITE, FILE_TYPE_STATIC, 42);
  pbl_test_assert(fd >= 0);
  // Open files are found in the descriptor cache
  pbl_test_assert_eq(pfs_stat("st", &size), 0);
  pbl_test_assert_eq(size, 42);
  pfs_close(fd);

  // and closed ones on the flash too, after a reboot
  pfs_reset_all_state();
  pfs_init(false);
  size = 0;
  pbl_test_assert_eq(pfs_stat("st", &size), 0);
  pbl_test_assert_eq(size, 42);
  pbl_test_assert_eq(pfs_stat("", &size), -EINVAL);
}

PBL_TEST(pfs, no_create) {
  int fd = pfs_open("nc", OP_FLAG_READ | OP_FLAG_WRITE | OP_FLAG_NO_CREATE, FILE_TYPE_STATIC, 10);
  pbl_test_assert_eq(fd, -ENOENT);
  pbl_test_assert(!prv_file_exists("nc"));

  fd = pfs_open("nc", OP_FLAG_WRITE, FILE_TYPE_STATIC, 10);
  pbl_test_assert(fd >= 0);
  pfs_close(fd);
  fd = pfs_open("nc", OP_FLAG_READ | OP_FLAG_WRITE | OP_FLAG_NO_CREATE, FILE_TYPE_STATIC, 0);
  pbl_test_assert(fd >= 0);
  pbl_test_assert_eq(pfs_get_file_size(fd), 10);
  pfs_close(fd);
}

PBL_TEST(pfs, deferred_create) {
  const uint32_t space = get_available_pfs_space();

  int fd = pfs_open("dc", OP_FLAG_READ | OP_FLAG_WRITE | OP_FLAG_DEFER_CREATE, FILE_TYPE_STATIC, 0);
  pbl_test_assert(fd >= 0);
  pbl_test_assert_eq(pfs_get_file_size(fd), 0);
  pbl_test_assert_eq(get_available_pfs_space(), space);

  // The name is taken, but the file is not on the flash yet
  size_t size;
  pbl_test_assert_eq(pfs_stat("dc", &size), -ENOENT);
  pbl_test_assert_eq(pfs_open("dc", OP_FLAG_READ, FILE_TYPE_STATIC, 0), -EBUSY);
  uint8_t buf[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
  pbl_test_assert_eq(pfs_write(fd, buf, 1), -EFBIG);
  pbl_test_assert_eq(pfs_read(fd, buf, 1), -ERANGE);

  pbl_test_assert_eq(pfs_create_deferred(fd, 0), -EINVAL);
  pbl_test_assert_eq(pfs_create_deferred(fd, sizeof(buf)), 0);
  pbl_test_assert_eq(pfs_create_deferred(fd, sizeof(buf)), -EALREADY);
  pbl_test_assert_eq(pfs_get_file_size(fd), sizeof(buf));
  pbl_test_assert(get_available_pfs_space() < space);
  pbl_test_assert_eq(pfs_write(fd, buf, sizeof(buf)), sizeof(buf));
  pbl_test_assert_eq(pfs_close(fd), 0);

  pfs_reset_all_state();
  pfs_init(false);
  fd = pfs_open("dc", OP_FLAG_READ, FILE_TYPE_STATIC, 0);
  pbl_test_assert(fd >= 0);
  uint8_t rbuf[sizeof(buf)];
  pbl_test_assert_eq(pfs_read(fd, rbuf, sizeof(rbuf)), sizeof(rbuf));
  pbl_test_assert(memcmp(rbuf, buf, sizeof(buf)) == 0);
  pfs_close(fd);
}

PBL_TEST(pfs, deferred_create_never_created) {
  const uint32_t space = get_available_pfs_space();

  int fd = pfs_open("dn", OP_FLAG_WRITE | OP_FLAG_DEFER_CREATE, FILE_TYPE_STATIC, 0);
  pbl_test_assert(fd >= 0);
  pbl_test_assert_eq(pfs_close(fd), 0);

  pbl_test_assert(!prv_file_exists("dn"));
  pbl_test_assert_eq(get_available_pfs_space(), space);
}

static void prv_create_file(const char *name, uint8_t fill, size_t len) {
  uint8_t buf[len];
  memset(buf, fill, len);
  int fd = pfs_open(name, OP_FLAG_WRITE, FILE_TYPE_STATIC, len);
  pbl_test_assert(fd >= 0);
  pbl_test_assert_eq(pfs_write(fd, buf, len), len);
  pfs_close(fd);
}

static void prv_assert_file(const char *name, uint8_t fill, size_t len) {
  int fd = pfs_open(name, OP_FLAG_READ, FILE_TYPE_STATIC, 0);
  pbl_test_assert(fd >= 0);
  pbl_test_assert_eq(pfs_get_file_size(fd), len);
  uint8_t buf[len];
  pbl_test_assert_eq(pfs_read(fd, buf, len), len);
  for (size_t i = 0; i < len; i++) {
    pbl_test_assert_eq(buf[i], fill);
  }
  pfs_close(fd);
}

// Closing an overwrite that was never created must keep the original
PBL_TEST(pfs, deferred_overwrite_never_created) {
  prv_create_file("do", 0x11, 20);

  int fd = pfs_open("do", OP_FLAG_OVERWRITE | OP_FLAG_DEFER_CREATE, FILE_TYPE_STATIC, 0);
  pbl_test_assert(fd >= 0);
  prv_assert_file("do", 0x11, 20);
  pbl_test_assert_eq(pfs_close(fd), 0);
  prv_assert_file("do", 0x11, 20);

  pfs_reset_all_state();
  pfs_init(false);
  prv_assert_file("do", 0x11, 20);
}

PBL_TEST(pfs, deferred_overwrite) {
  pbl_test_assert_eq(pfs_open("dw", OP_FLAG_OVERWRITE | OP_FLAG_DEFER_CREATE, FILE_TYPE_STATIC, 0),
                     -ENOENT);

  prv_create_file("dw", 0x11, 20);
  int fd = pfs_open("dw", OP_FLAG_OVERWRITE | OP_FLAG_DEFER_CREATE, FILE_TYPE_STATIC, 0);
  pbl_test_assert(fd >= 0);
  pbl_test_assert_eq(pfs_create_deferred(fd, 30), 0);
  uint8_t buf[30];
  memset(buf, 0x22, sizeof(buf));
  pbl_test_assert_eq(pfs_write(fd, buf, sizeof(buf)), sizeof(buf));
  prv_assert_file("dw", 0x11, 20);

  // A reboot before the close keeps the original
  pfs_reset_all_state();
  pfs_init(false);
  prv_assert_file("dw", 0x11, 20);

  fd = pfs_open("dw", OP_FLAG_OVERWRITE | OP_FLAG_DEFER_CREATE, FILE_TYPE_STATIC, 0);
  pbl_test_assert(fd >= 0);
  pbl_test_assert_eq(pfs_create_deferred(fd, 30), 0);
  pbl_test_assert_eq(pfs_write(fd, buf, sizeof(buf)), sizeof(buf));
  pbl_test_assert_eq(pfs_close(fd), 0);
  prv_assert_file("dw", 0x22, 30);
}

extern void test_override_last_written_page(uint16_t start_page);
extern void test_force_recalc_of_gc_region(void);
// On boot, we scan pfs for the last page which was written. We then scan for a garbage collection
// sector (requirement is that no files exist in the entire sector) & use the last page as a
// starting point for where we will create initialize new files.
//
// There is a perfect storm of events which can lead to corruption on reboot. The sequence is as
// follows: 1) The last written file is deleted right before a reboot 2) No other files exist in the
// same sector as the one where the last file was deleted
//
// Upon reboot, a file could be created in this region & then later deleted when a garbage
// collection was needed. In practice, I think this is most likely to happen after issuing a command
// like 'factory reset fast' which we rely on heavily for automated testing
PBL_TEST(pfs, start_page_collides_with_gc_page) {
  pfs_format(true);

  const uint8_t pages_per_sector = SECTOR_SIZE_BYTES / PFS_SECTOR_SIZE;
  const uint8_t start_page_offset = pages_per_sector / 2;

  test_override_last_written_page(start_page_offset);
  test_force_recalc_of_gc_region();
  pfs_init(false);

  int expected_remaining_files = pages_per_sector - 1;

  // scatter files across two sectors
  for (int i = 0; i < (pages_per_sector + start_page_offset); i++) {
    char filename[20];
    snprintf(filename, sizeof(filename), "test%d", i + start_page_offset);
    int fd = pfs_open(filename, OP_FLAG_WRITE, FILE_TYPE_STATIC, 10);
    pbl_test_assert(fd >= 0);
    pfs_close(fd);

    // delete some files in the region so a garbage collection will do something
    if (i >= expected_remaining_files) {
      pfs_remove(filename);
    }
  }

  test_force_garbage_collection(pages_per_sector);

  for (int i = 0; i < expected_remaining_files; i++) {
    char filename[20];
    snprintf(filename, sizeof(filename), "test%d", i + start_page_offset);
    int fd = pfs_open(filename, OP_FLAG_READ, FILE_TYPE_STATIC, 10);
    pbl_test_assert(fd >= 0);
    pfs_close(fd);
  }
}

PBL_TEST(pfs, doesnt_give_out_fd_zero) {
  for (int i = 5; i > 0; --i) {
    char filename[20];
    snprintf(filename, sizeof(filename), "test%d", i);
    int fd = pfs_open(filename, OP_FLAG_WRITE, FILE_TYPE_STATIC, 10);
    pbl_test_assert(fd > 0);
  }
}

// PageHeader field offsets/masks, mirroring the layout in pfs.c, so the tests
// can corrupt and inspect raw page headers.
#define PAGE_HDR_FLAGS_OFFSET 3
#define PAGE_HDR_CRC_OFFSET   24
#define PAGE_HDR_FLAG_DELETED (1 << 1)

static void prv_corrupt_page_hdr_crc(uint16_t page) {
  const uint32_t bad_crc = 0;
  ftl_write((uint8_t *)&bad_crc, sizeof(bad_crc),
            ((uint32_t)page * PFS_SECTOR_SIZE) + PAGE_HDR_CRC_OFFSET);
}

// A failed header check on a cached fd must fall back to the flash scan
// instead of failing the open with the raw header status.
PBL_TEST(pfs, corrupt_cached_header_falls_back_to_scan) {
  int fd = pfs_open(TEST_FILE_A_NAME, OP_FLAG_READ, 0, 0);
  pbl_test_assert(fd >= 0);
  uint16_t start_page = test_get_file_start_page(fd);
  pfs_close(fd);

  prv_corrupt_page_hdr_crc(start_page);

  // The cached-header check fails, the scan finds no valid copy, and the
  // read-only open reports the file as missing.
  fd = pfs_open(TEST_FILE_A_NAME, OP_FLAG_READ, 0, 0);
  pbl_test_assert_eq(fd, -ENOENT);
}

// A corrupt page which still matches a file name must get unlinked once a
// scan finds a valid copy of the file, instead of shadowing scans forever.
PBL_TEST(pfs, stale_corrupt_duplicate_is_unlinked) {
  const char *name = "dupfile";
  char v1[] = "version 1";
  int fd = pfs_open(name, OP_FLAG_WRITE, FILE_TYPE_STATIC, sizeof(v1));
  pbl_test_assert(fd >= 0);
  pbl_test_assert_eq(pfs_write(fd, (uint8_t *)v1, sizeof(v1)), sizeof(v1));
  uint16_t old_page = test_get_file_start_page(fd);
  pfs_close(fd);

  prv_corrupt_page_hdr_crc(old_page);

  // Re-opening for write falls back to the scan, finds no valid copy and
  // recreates the file elsewhere.
  char v2[] = "version 2";
  fd = pfs_open(name, OP_FLAG_WRITE, FILE_TYPE_STATIC, sizeof(v2));
  pbl_test_assert(fd >= 0);
  uint16_t new_page = test_get_file_start_page(fd);
  pbl_test_assert(new_page != old_page);
  pbl_test_assert_eq(pfs_write(fd, (uint8_t *)v2, sizeof(v2)), sizeof(v2));
  pfs_close(fd);

  // Simulate a reboot so the next open scans flash: it skips the corrupt
  // page, finds the valid copy and unlinks the stale one.
  pfs_reset_all_state();
  pfs_init(false);

  char rbuf[sizeof(v2)];
  fd = pfs_open(name, OP_FLAG_READ, 0, 0);
  pbl_test_assert(fd >= 0);
  pbl_test_assert_eq(pfs_read(fd, (uint8_t *)rbuf, sizeof(rbuf)), sizeof(rbuf));
  pbl_test_assert(memcmp(rbuf, v2, sizeof(v2)) == 0);
  pfs_close(fd);

  uint8_t page_flags;
  ftl_read(&page_flags, sizeof(page_flags),
           ((uint32_t)old_page * PFS_SECTOR_SIZE) + PAGE_HDR_FLAGS_OFFSET);
  pbl_test_assert((~page_flags & PAGE_HDR_FLAG_DELETED) != 0);
}
