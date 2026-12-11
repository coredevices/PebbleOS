/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <pbl/loader/loader.h>

#include <pbl_test.h>

#define HEADER_SIZE 0x10
#define FILE_SIZE   0x40
#define MEM_SIZE    0x80
#define DST_SIZE    0x100

static uint8_t s_src[0x200];
static size_t s_src_len;
static int s_read_error;
static uint8_t s_dst[DST_SIZE];
static struct pbl_loader_image s_img;

static int prv_read(void *ctx, size_t offset, void *buf, size_t len) {
  if (s_read_error) {
    return s_read_error;
  }
  if ((offset > s_src_len) || (len > s_src_len - offset)) {
    return -EIO;
  }
  memcpy(buf, &s_src[offset], len);
  return 0;
}

static const struct pbl_loader_source s_source = {.read = prv_read};

static void prv_put32(uint8_t *p, uint32_t value) {
  memcpy(p, &value, sizeof(value));
}

static uint32_t prv_get32(const uint8_t *p) {
  uint32_t value;
  memcpy(&value, p, sizeof(value));
  return value;
}

static void prv_add_reloc(uint32_t target, uint32_t value) {
  prv_put32(&s_src[target], value);
  prv_put32(&s_src[s_img.reloc_offset + s_img.reloc_count * 4], target);
  s_img.reloc_count++;
  s_src_len = s_img.reloc_offset + s_img.reloc_count * 4;
}

static int prv_load(pbl_loader_address_t address, void *ctx) {
  int ret = pbl_loader_copy(&s_img, &s_source, s_dst, sizeof(s_dst));
  if (ret < 0) {
    return ret;
  }
  return pbl_loader_relocate(&s_img, &s_source, s_dst, sizeof(s_dst), address, ctx);
}

static uint32_t prv_offset_address(void *ctx, const void *addr) {
  return *(uint32_t *)ctx + (uint32_t)((const uint8_t *)addr - s_dst);
}

PBL_TEST_SETUP(loader) {
  for (size_t i = 0; i < sizeof(s_src); ++i) {
    s_src[i] = (uint8_t)i;
  }
  memset(s_dst, 0xa5, sizeof(s_dst));
  s_read_error = 0;
  s_img = (struct pbl_loader_image){
    .file_size = FILE_SIZE,
    .mem_size = MEM_SIZE,
    .header_size = HEADER_SIZE,
    .reloc_offset = FILE_SIZE,
  };
  s_src_len = FILE_SIZE;
}

PBL_TEST(loader, copies_file_part_and_zero_fills) {
  pbl_test_assert_eq(prv_load(nullptr, nullptr), 0);

  pbl_test_assert_eq(memcmp(s_dst, s_src, FILE_SIZE), 0);
  for (size_t i = FILE_SIZE; i < MEM_SIZE; ++i) {
    pbl_test_assert_eq(s_dst[i], 0);
  }
  pbl_test_assert_eq(s_dst[MEM_SIZE], 0xa5);
}

PBL_TEST(loader, relocates_to_destination) {
  prv_add_reloc(0x20, 0x30);
  prv_add_reloc(0x24, 0x70);

  pbl_test_assert_eq(prv_load(nullptr, nullptr), 0);

  pbl_test_assert_eq(prv_get32(&s_dst[0x20]), (uint32_t)(uintptr_t)&s_dst[0x30]);
  pbl_test_assert_eq(prv_get32(&s_dst[0x24]), (uint32_t)(uintptr_t)&s_dst[0x70]);
}

PBL_TEST(loader, relocates_through_translation) {
  uint32_t base = 0x20000000;
  prv_add_reloc(0x20, 0x30);

  pbl_test_assert_eq(prv_load(prv_offset_address, &base), 0);

  pbl_test_assert_eq(prv_get32(&s_dst[0x20]), base + 0x30);
}

PBL_TEST(loader, clears_the_table_area) {
  prv_add_reloc(0x20, 0x30);

  pbl_test_assert_eq(prv_load(nullptr, nullptr), 0);

  pbl_test_assert_eq(prv_get32(&s_dst[FILE_SIZE]), 0);
}

PBL_TEST(loader, clears_a_table_past_mem_size) {
  s_img.mem_size = FILE_SIZE;
  for (uint32_t i = 0; i < 8; ++i) {
    prv_add_reloc(0x20 + i * 4, 0x10);
  }

  pbl_test_assert_eq(prv_load(nullptr, nullptr), 0);

  for (size_t i = FILE_SIZE; i < FILE_SIZE + 8 * 4; ++i) {
    pbl_test_assert_eq(s_dst[i], 0);
  }
}

PBL_TEST(loader, reads_table_from_any_offset) {
  s_img.reloc_offset = 0x180;
  prv_add_reloc(0x20, 0x30);

  pbl_test_assert_eq(prv_load(nullptr, nullptr), 0);

  pbl_test_assert_eq(prv_get32(&s_dst[0x20]), (uint32_t)(uintptr_t)&s_dst[0x30]);
}

PBL_TEST(loader, relocates_unaligned_slots_and_table) {
  s_img.file_size = FILE_SIZE - 1;
  s_img.reloc_offset = FILE_SIZE - 1;
  prv_add_reloc(0x21, 0x30);

  pbl_test_assert_eq(prv_load(nullptr, nullptr), 0);

  pbl_test_assert_eq(prv_get32(&s_dst[0x21]), (uint32_t)(uintptr_t)&s_dst[0x30]);
}

PBL_TEST(loader, accepts_one_past_the_end) {
  prv_add_reloc(0x20, MEM_SIZE);

  pbl_test_assert_eq(prv_load(nullptr, nullptr), 0);

  pbl_test_assert_eq(prv_get32(&s_dst[0x20]), (uint32_t)(uintptr_t)&s_dst[MEM_SIZE]);
}

PBL_TEST(loader, accepts_a_target_right_past_the_header) {
  prv_add_reloc(HEADER_SIZE, 0x30);

  pbl_test_assert_eq(prv_load(nullptr, nullptr), 0);
}

PBL_TEST(loader, refuses_a_target_in_the_header) {
  prv_add_reloc(HEADER_SIZE - 1, 0x30);

  pbl_test_assert_eq(prv_load(nullptr, nullptr), -EINVAL);
}

PBL_TEST(loader, refuses_a_target_crossing_the_file_end) {
  prv_add_reloc(FILE_SIZE - 3, 0x30);

  pbl_test_assert_eq(prv_load(nullptr, nullptr), -EINVAL);
}

PBL_TEST(loader, refuses_a_target_past_the_file_end) {
  prv_add_reloc(0x20, 0x30);
  prv_put32(&s_src[s_img.reloc_offset], 0xfffffffe);

  pbl_test_assert_eq(prv_load(nullptr, nullptr), -EINVAL);
}

PBL_TEST(loader, refuses_a_value_past_mem_size) {
  prv_add_reloc(0x20, MEM_SIZE + 1);

  pbl_test_assert_eq(prv_load(nullptr, nullptr), -EINVAL);
}

PBL_TEST(loader, clears_the_table_after_a_bad_entry) {
  prv_add_reloc(0x20, 0x30);
  prv_add_reloc(0x04, 0x30);

  pbl_test_assert_eq(prv_load(nullptr, nullptr), -EINVAL);

  pbl_test_assert_eq(prv_get32(&s_dst[FILE_SIZE]), 0);
  pbl_test_assert_eq(prv_get32(&s_dst[FILE_SIZE + 4]), 0);
}

PBL_TEST(loader, refuses_an_image_larger_than_destination) {
  s_img.mem_size = DST_SIZE + 1;

  pbl_test_assert_eq(pbl_loader_copy(&s_img, &s_source, s_dst, sizeof(s_dst)), -ENOMEM);
}

PBL_TEST(loader, refuses_an_inconsistent_layout) {
  s_img.file_size = MEM_SIZE + 1;
  pbl_test_assert_eq(pbl_loader_copy(&s_img, &s_source, s_dst, sizeof(s_dst)), -EINVAL);

  test_loader__setup();
  s_img.header_size = FILE_SIZE + 1;
  pbl_test_assert_eq(pbl_loader_copy(&s_img, &s_source, s_dst, sizeof(s_dst)), -EINVAL);
}

PBL_TEST(loader, refuses_a_table_larger_than_destination) {
  s_img.reloc_count = (DST_SIZE - FILE_SIZE) / 4 + 1;

  pbl_test_assert_eq(pbl_loader_relocate(&s_img, &s_source, s_dst, sizeof(s_dst), nullptr, nullptr),
                     -ENOMEM);
}

PBL_TEST(loader, refuses_a_table_size_overflow) {
  s_img.reloc_count = SIZE_MAX / 2;

  pbl_test_assert_eq(pbl_loader_relocate(&s_img, &s_source, s_dst, sizeof(s_dst), nullptr, nullptr),
                     -ENOMEM);
}

PBL_TEST(loader, forwards_read_errors) {
  s_read_error = -EIO;
  pbl_test_assert_eq(pbl_loader_copy(&s_img, &s_source, s_dst, sizeof(s_dst)), -EIO);

  s_read_error = 0;
  pbl_test_assert_eq(pbl_loader_copy(&s_img, &s_source, s_dst, sizeof(s_dst)), 0);
  s_img.reloc_count = 1;
  s_read_error = -EIO;
  pbl_test_assert_eq(pbl_loader_relocate(&s_img, &s_source, s_dst, sizeof(s_dst), nullptr, nullptr),
                     -EIO);
}
