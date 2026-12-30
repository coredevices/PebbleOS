/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_spi_flash.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/board/partitions.h>
#include <pbl/drivers/flash/driver.h>
#include <pbl/util/math.h>

#include <pbl_test.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

typedef struct FakeFlashState {
  uint32_t offset;
  uint32_t length;
  uint32_t bytes_left_till_write_failure;
  jmp_buf *jmp_on_failure;
  uint32_t fail_ops;
  uint32_t fail_begin;
  uint32_t fail_end;
  int fail_err;
  const uint8_t *fail_pattern;
  size_t fail_pattern_len;
  uint8_t *storage; //! Allocated buffer of length bytes.
  uint32_t read_count;
  uint32_t write_count;
  uint32_t erase_count;
} FakeFlashState;

static FakeFlashState s_state = {};

void fake_spi_flash_erase(void) {
  memset(s_state.storage, 0xff, s_state.length);
}

void fake_spi_flash_cleanup(void) {
  free(s_state.storage);
  s_state.storage = nullptr;
  s_state = (FakeFlashState){};
}

//! @param offset the offset at which this fake region of flash begins.
//! @param length the length of this fake region of flash.
void fake_spi_flash_init(uint32_t offset, uint32_t length) {
  // Clients are not required to cleanup due to prior code, so do so here.
  fake_spi_flash_cleanup();

  // Tests pass small windows: grow them over the partitions code reaches past the filesystem.
  const uint32_t end = PART_SHARED_PRF_STORAGE_OFFSET + PART_SHARED_PRF_STORAGE_SIZE;
  if (offset + length < end) {
    length = end - offset;
  }

  s_state.offset = offset;
  s_state.length = length;
  s_state.storage = malloc(length);
  s_state.write_count = 0;
  // Note: this is a harness failure, not a code failure.
  pbl_test_assert(s_state.storage != nullptr);
  memset(s_state.storage, 0xff, length);
}

void fake_flash_assert_untouched_outside(uint32_t begin, uint32_t end) {
  for (uint32_t addr = s_state.offset; addr < s_state.offset + s_state.length; addr++) {
    if (addr >= begin && addr < end) {
      continue;
    }
    pbl_test_assert(s_state.storage[addr - s_state.offset] == 0xff);
  }
}

void fake_spi_flash_populate_from_file(char *path, uint32_t offset) {
  pbl_test_assert(s_state.storage);
  pbl_test_assert(offset >= s_state.offset);
  pbl_test_assert((offset - s_state.offset) <= s_state.length);

  // find the offset in the storage array
  uint32_t fake_offset = offset - s_state.offset;

  // check that file exists and fits in buffer
  struct stat st;
  pbl_test_assert(stat(path, &st) == 0);
  pbl_test_assert(st.st_size < (s_state.length - fake_offset));

  FILE *file = fopen(path, "r");
  pbl_test_assert(file);

  // copy file to fake flash storage
  pbl_test_assert(fread(&s_state.storage[fake_offset], 1, st.st_size, file) > 0);
}

void fake_spi_flash_force_future_failure(int after_n_bytes, jmp_buf *retire_to) {
  s_state.bytes_left_till_write_failure = after_n_bytes;
  s_state.jmp_on_failure = retire_to;
}

void fake_spi_flash_set_failure(uint32_t ops, uint32_t begin, uint32_t end, int err) {
  s_state.fail_ops = ops;
  s_state.fail_begin = begin;
  s_state.fail_end = end;
  s_state.fail_err = err;
}

void fake_spi_flash_fail_writes_containing(const void *pattern, size_t len) {
  s_state.fail_pattern = pattern;
  s_state.fail_pattern_len = len;
}

static bool prv_has_fail_pattern(const uint8_t *data, size_t len) {
  const size_t pattern_len = s_state.fail_pattern_len;
  if (pattern_len == 0) {
    return false;
  }

  for (size_t i = 0; i + pattern_len <= len; i++) {
    if (memcmp(data + i, s_state.fail_pattern, pattern_len) == 0) {
      return true;
    }
  }

  return false;
}

static void prv_check_range(uint32_t addr, size_t len) {
  pbl_test_assert(addr >= s_state.offset);
  pbl_test_assert(addr + len <= s_state.offset + s_state.length);
}

static int prv_forced_error(uint32_t op, uint32_t addr, size_t len) {
  if (((s_state.fail_ops & op) == 0U) || (addr >= s_state.fail_end) ||
      (addr + len <= s_state.fail_begin)) {
    return 0;
  }

  return s_state.fail_err;
}

int pbl_flash_read(const struct pbl_flash *flash, uint32_t addr, void *buf, size_t len) {
  prv_check_range(addr, len);

  int err = prv_forced_error(FAKE_SPI_FLASH_OP_READ, addr, len);
  if (err != 0) {
    return err;
  }

  ++s_state.read_count;
  memcpy(buf, s_state.storage + (addr - s_state.offset), len);

  return 0;
}

int pbl_flash_write(const struct pbl_flash *flash, uint32_t addr, const void *buf, size_t len) {
  const uint8_t *src = buf;

  prv_check_range(addr, len);

  int err = prv_forced_error(FAKE_SPI_FLASH_OP_WRITE, addr, len);
  if (err != 0) {
    return err;
  }

  if (prv_has_fail_pattern(src, len)) {
    return -EIO;
  }

  ++s_state.write_count;

  for (size_t i = 0; i < len; ++i) {
    if (s_state.jmp_on_failure != nullptr) {
      if (s_state.bytes_left_till_write_failure == 0) {
        longjmp(*s_state.jmp_on_failure, 1);
      } else {
        s_state.bytes_left_till_write_failure--;
      }
    }
    // NOR flash only clears bits
    s_state.storage[addr - s_state.offset + i] &= src[i];
  }

  return 0;
}

static void prv_erase_block(uint32_t addr, uint32_t size) {
  ++s_state.erase_count;
  prv_check_range(addr, size);
  memset(&s_state.storage[addr - s_state.offset], 0xff, size);
}

int pbl_flash_erase(const struct pbl_flash *flash, uint32_t addr, size_t len) {
  pbl_test_assert((addr % SUBSECTOR_SIZE_BYTES) == 0);
  len = PBL_DIV_ROUND_UP(len, SUBSECTOR_SIZE_BYTES) * SUBSECTOR_SIZE_BYTES;

  int err = prv_forced_error(FAKE_SPI_FLASH_OP_ERASE, addr, len);
  if (err != 0) {
    return err;
  }

  while (len > 0) {
    uint32_t unit = SUBSECTOR_SIZE_BYTES;

    if ((addr % SECTOR_SIZE_BYTES) == 0 && len >= SECTOR_SIZE_BYTES) {
      unit = SECTOR_SIZE_BYTES;
    }
    prv_erase_block(addr, unit);
    addr += unit;
    len -= unit;
  }

  return 0;
}

int pbl_flash_erase_async(const struct pbl_flash *flash, uint32_t addr, size_t len,
                          pbl_flash_erase_cb_t cb, void *arg) {
  cb(pbl_flash_erase(flash, addr, len), arg);

  return 0;
}

bool pbl_flash_is_erased(const struct pbl_flash *flash, uint32_t addr, size_t len) {
  prv_check_range(addr, len);

  for (size_t i = 0; i < len; i++) {
    if (s_state.storage[addr - s_state.offset + i] != 0xff) {
      return false;
    }
  }

  return true;
}

int pbl_flash_protect(const struct pbl_flash *flash, uint32_t addr, size_t len) {
  return 0;
}

int pbl_flash_unprotect(const struct pbl_flash *flash) {
  return 0;
}

void pbl_flash_stop(const struct pbl_flash *flash) {
}

static const struct pbl_flash_geometry s_geometry = {
  .size = UINT32_MAX,
  .page_size = 256U,
  .sector_size = SECTOR_SIZE_BYTES,
  .subsector_size = SUBSECTOR_SIZE_BYTES,
};

static const struct pbl_flash s_flash = {
  .geometry = &s_geometry,
};

const struct pbl_flash *const FLASH = &s_flash;

const struct pbl_flash_geometry *pbl_flash_get_geometry(const struct pbl_flash *flash) {
  return flash->geometry;
}

bool pbl_flash_needs_erase(const struct pbl_flash *flash) {
  return (flash->geometry->flags & PBL_FLASH_NO_ERASE) == 0U;
}

uint32_t fake_flash_read_count(void) {
  return s_state.read_count;
}

uint32_t fake_flash_write_count(void) {
  return s_state.write_count;
}

uint32_t fake_flash_erase_count(void) {
  return s_state.erase_count;
}
