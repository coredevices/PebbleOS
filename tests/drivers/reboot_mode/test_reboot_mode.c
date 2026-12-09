/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/nvmem/driver.h>
#include <pbl/drivers/reboot_mode/nvmem.h>
#include <pbl/kernel/reboot.h>

#include <clar.h>

#define MEM_SIZE 8U

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_sys_off_handler, sys_off);

static uint8_t s_mem[MEM_SIZE];
static const char *s_cmd;

const char *pbl_sys_off_get_cmd(void) {
  return s_cmd;
}

static int prv_reg_read(const struct pbl_nvmem *nvmem, unsigned int offset, void *val,
                        size_t bytes) {
  memcpy(val, &s_mem[offset], bytes);
  return 0;
}

static int prv_reg_write(const struct pbl_nvmem *nvmem, unsigned int offset, const void *val,
                         size_t bytes) {
  memcpy(&s_mem[offset], val, bytes);
  return 0;
}

static const struct pbl_nvmem_ops s_nvmem_ops = {
  .reg_read = prv_reg_read,
  .reg_write = prv_reg_write,
};

PBL_DEVICE_STATE_DEFINE(s_nvmem);
static const struct pbl_nvmem s_nvmem =
    PBL_NVMEM_INIT(s_nvmem, "mem", nullptr, nullptr, &s_nvmem_ops, MEM_SIZE, 1U, 1U);

PBL_REBOOT_MODE_NVMEM_DEFINE(s_rm, "rm", PBL_NVMEM_CELL(&s_nvmem, 4U, 2U), {"normal", 0x10},
                             {"recovery", 0x0201}, {"factory-reset", 0x30});

static void prv_restart(const char *cmd) {
  s_cmd = cmd;
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_sys_off_handler, sys_off, h) {
    if (h->mode == PBL_SYS_OFF_RESTART) {
      h->handler(h->mode, h->user_data);
    }
  }
}

static void prv_boot(void) {
  s_rm_device_state = (struct pbl_device_state){};
  cl_assert_equal_i(pbl_device_init(&s_rm.dev), 0);
}

void test_reboot_mode__initialize(void) {
  memset(s_mem, 0xAA, sizeof(s_mem));
  s_mem[4] = 0U;
  s_mem[5] = 0U;
  s_cmd = nullptr;
  cl_assert_equal_i(pbl_device_init(&s_nvmem.dev), 0);
  prv_boot();
}

void test_reboot_mode__records_the_command_in_little_endian(void) {
  prv_restart("recovery");
  cl_assert_equal_i(s_mem[4], 0x01);
  cl_assert_equal_i(s_mem[5], 0x02);
  cl_assert_equal_i(s_mem[3], 0xAA);
  cl_assert_equal_i(s_mem[6], 0xAA);
}

void test_reboot_mode__reports_and_clears_the_last_mode(void) {
  const char *mode;

  prv_restart("recovery");
  prv_boot();
  cl_assert_equal_i(pbl_reboot_mode_get(&s_rm, &mode), 0);
  cl_assert_equal_s(mode, "recovery");
  cl_assert_equal_i(s_mem[4], 0U);
  cl_assert_equal_i(s_mem[5], 0U);

  prv_boot();
  cl_assert_equal_i(pbl_reboot_mode_get(&s_rm, &mode), 0);
  cl_assert(mode == nullptr);
}

void test_reboot_mode__no_command_is_normal(void) {
  const char *mode;

  prv_restart(nullptr);
  prv_boot();
  cl_assert_equal_i(pbl_reboot_mode_get(&s_rm, &mode), 0);
  cl_assert_equal_s(mode, "normal");
}

void test_reboot_mode__separators_become_dashes(void) {
  const char *mode;

  prv_restart("factory reset");
  prv_boot();
  cl_assert_equal_i(pbl_reboot_mode_get(&s_rm, &mode), 0);
  cl_assert_equal_s(mode, "factory-reset");
}

void test_reboot_mode__unknown_command_records_nothing(void) {
  prv_restart("bootloader");
  cl_assert_equal_i(s_mem[4], 0U);
  cl_assert_equal_i(s_mem[5], 0U);
}

void test_reboot_mode__not_ready(void) {
  const char *mode;

  s_rm_device_state = (struct pbl_device_state){};
  cl_assert_equal_i(pbl_reboot_mode_get(&s_rm, &mode), -ENODEV);
}
