/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/flash/driver.h>

#include <clar.h>
#include <mfg/mfg_serials.h>

#define REGION_LEN 256U
#define CELL_LEN   32U

// Fakes
//////////////////////////////////////////////////////////

static const struct pbl_flash s_flash;
const struct pbl_flash *const FLASH = &s_flash;

// The three cells share region 0
static const struct pbl_flash_otp_cell s_cells[] = {
  {.name = "hw-version", .offset = 0U, .len = CELL_LEN},
  {.name = "serial-number", .offset = CELL_LEN, .len = CELL_LEN},
  {.name = "pcba-serial-number", .offset = 2U * CELL_LEN, .len = CELL_LEN},
};

static uint8_t s_otp[REGION_LEN];
static bool s_locked;

const struct pbl_flash_otp_cell *pbl_flash_otp_cell_get(const struct pbl_flash *flash,
                                                        const char *name) {
  for (size_t i = 0U; i < sizeof(s_cells) / sizeof(s_cells[0]); i++) {
    if (strcmp(s_cells[i].name, name) == 0) {
      return &s_cells[i];
    }
  }

  return nullptr;
}

size_t pbl_flash_otp_cell_get_size(const struct pbl_flash_otp_cell *cell) {
  return cell->len;
}

int pbl_flash_otp_cell_read(const struct pbl_flash *flash, const struct pbl_flash_otp_cell *cell,
                            void *buf, size_t len) {
  if (len < cell->len) {
    return -EINVAL;
  }

  memcpy(buf, &s_otp[cell->offset], cell->len);
  return 0;
}

int pbl_flash_otp_cell_write(const struct pbl_flash *flash, const struct pbl_flash_otp_cell *cell,
                             const void *buf, size_t len) {
  if (len > cell->len) {
    return -EINVAL;
  }

  if (s_locked) {
    return -EROFS;
  }

  for (size_t i = 0U; i < len; i++) {
    s_otp[cell->offset + i] &= ((const uint8_t *)buf)[i];
  }
  return 0;
}

int pbl_flash_otp_cell_is_locked(const struct pbl_flash *flash,
                                 const struct pbl_flash_otp_cell *cell, bool *locked) {
  cl_assert(cell->offset + cell->len <= REGION_LEN);
  *locked = s_locked;
  return 0;
}

// Tests
//////////////////////////////////////////////////////////

void test_mfg_serials__initialize(void) {
  memset(s_otp, 0xff, sizeof(s_otp));
  s_locked = false;
}

void test_mfg_serials__blank(void) {
  cl_assert_equal_s(mfg_get_hw_version(), "XXXXXXXX");
  cl_assert_equal_s(mfg_get_serial_number(), "XXXXXXXXXXXX");
  cl_assert_equal_s(mfg_get_pcba_serial_number(), "XXXXXXXXXXXX");
}

void test_mfg_serials__written_and_locked(void) {
  cl_assert_equal_i(mfg_write_hw_version("ABCDEFG", 7), MfgSerialsResultSuccess);
  cl_assert_equal_i(mfg_write_serial_number("ABCDEFGHIJKL", 12), MfgSerialsResultSuccess);
  cl_assert_equal_i(mfg_write_pcba_serial_number("01234567901", 11), MfgSerialsResultSuccess);
  cl_assert_equal_s((const char *)&s_otp[CELL_LEN], "ABCDEFGHIJKL");
  s_locked = true;

  cl_assert_equal_s(mfg_get_hw_version(), "ABCDEFG");
  cl_assert_equal_s(mfg_get_serial_number(), "ABCDEFGHIJKL");
  cl_assert_equal_s(mfg_get_pcba_serial_number(), "01234567901");
}

void test_mfg_serials__unlocked_region_is_not_set(void) {
  cl_assert_equal_i(mfg_write_serial_number("ABCDEFGHIJKL", 12), MfgSerialsResultSuccess);

  cl_assert_equal_s(mfg_get_serial_number(), "XXXXXXXXXXXX");
}

void test_mfg_serials__blank_cell_of_locked_region_is_not_set(void) {
  cl_assert_equal_i(mfg_write_serial_number("ABCDEFGHIJKL", 12), MfgSerialsResultSuccess);
  s_locked = true;

  cl_assert_equal_s(mfg_get_hw_version(), "XXXXXXXX");
  cl_assert_equal_s(mfg_get_pcba_serial_number(), "XXXXXXXXXXXX");
}

void test_mfg_serials__unterminated_cell_is_not_set(void) {
  memset(&s_otp[CELL_LEN], 'A', CELL_LEN);
  s_locked = true;

  cl_assert_equal_s(mfg_get_serial_number(), "XXXXXXXXXXXX");
}

void test_mfg_serials__written_once(void) {
  cl_assert_equal_i(mfg_write_serial_number("ABCDEFGHIJKL", 12), MfgSerialsResultSuccess);
  cl_assert_equal_i(mfg_write_serial_number("012345678901", 12), MfgSerialsResultFailNoMoreSpace);
  cl_assert_equal_i(mfg_write_pcba_serial_number("01234567901", 11), MfgSerialsResultSuccess);
  cl_assert_equal_i(mfg_write_pcba_serial_number("abcdefghijkx", 12),
                    MfgSerialsResultFailNoMoreSpace);
  s_locked = true;

  cl_assert_equal_s(mfg_get_serial_number(), "ABCDEFGHIJKL");
  cl_assert_equal_s(mfg_get_pcba_serial_number(), "01234567901");
}

void test_mfg_serials__lengths(void) {
  cl_assert_equal_i(mfg_write_serial_number("ABCDEFGHIJKLM", 13),
                    MfgSerialsResultFailIncorrectLength);
  cl_assert_equal_i(mfg_write_serial_number("ABCDEFGHIJK", 11),
                    MfgSerialsResultFailIncorrectLength);
  cl_assert_equal_i(mfg_write_pcba_serial_number("abcdefghijkxyz", 14),
                    MfgSerialsResultFailIncorrectLength);
  cl_assert_equal_i(mfg_write_hw_version("0123456789", 10), MfgSerialsResultFailIncorrectLength);
  s_locked = true;

  cl_assert_equal_s(mfg_get_serial_number(), "XXXXXXXXXXXX");
  cl_assert_equal_s(mfg_get_pcba_serial_number(), "XXXXXXXXXXXX");
  cl_assert_equal_s(mfg_get_hw_version(), "XXXXXXXX");
}
