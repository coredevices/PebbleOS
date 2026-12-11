/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "../fake_spi_bus.h"

#include <errno.h>
#include <string.h>

#include <pbl/drivers/spi/mem.h>
#include <pbl/drivers/spi/mem/spi.h>

#include <fake_mutex.h>
#include <pbl_test.h>

PBL_SPI_MEM_SPI_DEFINE(s_mem, "flash", &s_bus, 1, 8000000);

static const struct pbl_spi_mem *const s_flash = &s_mem_inst.mem;

#define OP(_opcode, _nbytes_addr, _addr, _dummy, _dir, _nbytes)        \
  ((struct pbl_spi_mem_op){                                            \
    .cmd = {.opcode = (_opcode), .buswidth = 1},                       \
    .addr = {.nbytes = (_nbytes_addr), .buswidth = 1, .val = (_addr)}, \
    .dummy = {.nbytes = (_dummy), .buswidth = 1},                      \
    .data = {.dir = (_dir), .buswidth = 1, .nbytes = (_nbytes)},       \
  })

PBL_TEST_SETUP(spi_mem_spi) {
  fake_spi_reset();
  s_mem_device_state = (struct pbl_device_state){0};
  pbl_test_assert_eq(pbl_device_init(&s_flash->dev), 0);
}

PBL_TEST_TEARDOWN(spi_mem_spi) {
  fake_mutex_reset(true);
}

PBL_TEST(spi_mem_spi, init_sets_up_device) {
  pbl_test_assert(pbl_device_is_ready(&s_bus.dev));
  pbl_test_assert_ptr_eq(s_fake_spi.configured, &s_mem_inst.dev);
  pbl_test_assert_eq(s_fake_spi.cs_flags[1], PBL_GPIO_OUTPUT_HIGH);
}

PBL_TEST(spi_mem_spi, init_failure) {
  fake_spi_reset();
  s_mem_device_state = (struct pbl_device_state){0};
  s_fake_spi.configure_ret = -ENOTSUP;
  pbl_test_assert_eq(pbl_device_init(&s_flash->dev), -ENOTSUP);
}

PBL_TEST(spi_mem_spi, supports_single_lane_only) {
  struct pbl_spi_mem_op op = OP(0x03, 3, 0, 0, PBL_SPI_MEM_DATA_IN, 16);

  pbl_test_assert(pbl_spi_mem_supports_op(s_flash, &op));

  op.cmd.buswidth = 2;
  pbl_test_assert(!pbl_spi_mem_supports_op(s_flash, &op));

  op = OP(0x03, 3, 0, 0, PBL_SPI_MEM_DATA_IN, 16);
  op.addr.buswidth = 4;
  pbl_test_assert(!pbl_spi_mem_supports_op(s_flash, &op));
  op.addr.nbytes = 0;
  pbl_test_assert(pbl_spi_mem_supports_op(s_flash, &op));

  op = OP(0x03, 5, 0, 0, PBL_SPI_MEM_DATA_IN, 16);
  pbl_test_assert(!pbl_spi_mem_supports_op(s_flash, &op));

  op = OP(0x0b, 3, 0, 1, PBL_SPI_MEM_DATA_IN, 16);
  pbl_test_assert(pbl_spi_mem_supports_op(s_flash, &op));
  op.dummy.buswidth = 4;
  pbl_test_assert(!pbl_spi_mem_supports_op(s_flash, &op));
  op.dummy.nbytes = 0;
  pbl_test_assert(pbl_spi_mem_supports_op(s_flash, &op));

  op = OP(0x0b, 3, 0, 9, PBL_SPI_MEM_DATA_IN, 16);
  pbl_test_assert(!pbl_spi_mem_supports_op(s_flash, &op));

  op = OP(0x03, 3, 0, 0, PBL_SPI_MEM_DATA_IN, 16);
  op.data.buswidth = 4;
  pbl_test_assert(!pbl_spi_mem_supports_op(s_flash, &op));
  op.data.dir = PBL_SPI_MEM_NO_DATA;
  op.data.nbytes = 0;
  pbl_test_assert(pbl_spi_mem_supports_op(s_flash, &op));

  op = OP(0x03, 3, 0, 0, PBL_SPI_MEM_DATA_IN, PBL_SPI_MEM_SPI_BUF_SIZE + 1U);
  pbl_test_assert(!pbl_spi_mem_supports_op(s_flash, &op));
}

PBL_TEST(spi_mem_spi, adjust_op_size) {
  struct pbl_spi_mem_op op = OP(0x03, 3, 0, 0, PBL_SPI_MEM_DATA_IN, 1000);

  pbl_test_assert_eq(pbl_spi_mem_adjust_op_size(s_flash, &op), 0);
  pbl_test_assert_eq(op.data.nbytes, PBL_SPI_MEM_SPI_BUF_SIZE);
  op.data.nbytes = 10;
  pbl_test_assert_eq(pbl_spi_mem_adjust_op_size(s_flash, &op), 0);
  pbl_test_assert_eq(op.data.nbytes, 10);
}

PBL_TEST(spi_mem_spi, command_only) {
  struct pbl_spi_mem_op op = OP(0x06, 0, 0, 0, PBL_SPI_MEM_NO_DATA, 0);

  pbl_test_assert_eq(pbl_spi_mem_exec_op(s_flash, &op), 0);
  pbl_test_assert_eq(s_fake_spi.starts, 1);
  pbl_test_assert_eq(s_fake_spi.lens[0], 1);
  pbl_test_assert_eq(s_fake_spi.tx[0], 0x06);
  pbl_test_assert(s_fake_spi.cs_level[1]);
}

PBL_TEST(spi_mem_spi, read_with_address_and_dummy) {
  static const uint8_t wire[] = {0, 0, 0, 0, 0, 0, 0xde, 0xad, 0xbe, 0xef};
  static const uint8_t expected_hdr[] = {0x0b, 0x12, 0x34, 0x56, 0xff, 0xff};
  uint8_t buf[4] = {0};
  struct pbl_spi_mem_op op = OP(0x0b, 3, 0x123456, 2, PBL_SPI_MEM_DATA_IN, sizeof(buf));

  op.data.buf.in = buf;
  s_fake_spi.rx = wire;

  pbl_test_assert_eq(pbl_spi_mem_exec_op(s_flash, &op), 0);
  pbl_test_assert_eq(s_fake_spi.starts, 2);
  pbl_test_assert_eq(s_fake_spi.lens[0], sizeof(expected_hdr));
  pbl_test_assert_eq(s_fake_spi.lens[1], sizeof(buf));
  pbl_test_assert_mem_eq(s_fake_spi.tx, expected_hdr, sizeof(expected_hdr));
  pbl_test_assert_mem_eq(buf, &wire[6], sizeof(buf));
}

PBL_TEST(spi_mem_spi, four_byte_address) {
  static const uint8_t expected[] = {0x13, 0x01, 0x02, 0x03, 0x04};
  uint8_t buf[1];
  struct pbl_spi_mem_op op = OP(0x13, 4, 0x01020304, 0, PBL_SPI_MEM_DATA_IN, 1);

  op.data.buf.in = buf;
  pbl_test_assert_eq(pbl_spi_mem_exec_op(s_flash, &op), 0);
  pbl_test_assert_mem_eq(s_fake_spi.tx, expected, sizeof(expected));
}

PBL_TEST(spi_mem_spi, write) {
  static const uint8_t data[] = {1, 2, 3};
  static const uint8_t expected[] = {0x02, 0x00, 0x10, 0x00, 1, 2, 3};
  struct pbl_spi_mem_op op = OP(0x02, 3, 0x1000, 0, PBL_SPI_MEM_DATA_OUT, sizeof(data));

  op.data.buf.out = data;
  pbl_test_assert_eq(pbl_spi_mem_exec_op(s_flash, &op), 0);
  pbl_test_assert_eq(s_fake_spi.starts, 2);
  pbl_test_assert_eq(s_fake_spi.lens[1], sizeof(data));
  pbl_test_assert_mem_eq(s_fake_spi.tx, expected, sizeof(expected));
}

PBL_TEST(spi_mem_spi, empty_data_phase) {
  struct pbl_spi_mem_op op = OP(0x02, 3, 0, 0, PBL_SPI_MEM_DATA_OUT, 0);

  pbl_test_assert_eq(pbl_spi_mem_exec_op(s_flash, &op), 0);
  op.data.dir = PBL_SPI_MEM_DATA_IN;
  pbl_test_assert_eq(pbl_spi_mem_exec_op(s_flash, &op), 0);
  pbl_test_assert_eq(s_fake_spi.starts, 2);
}

PBL_TEST(spi_mem_spi, read_error_leaves_buffer) {
  static const uint8_t wire[] = {0, 0, 0, 0, 0xaa};
  uint8_t buf[1] = {0x55};
  struct pbl_spi_mem_op op = OP(0x03, 3, 0, 0, PBL_SPI_MEM_DATA_IN, sizeof(buf));

  op.data.buf.in = buf;
  s_fake_spi.rx = wire;
  s_fake_spi.start_fail_at = 2;
  s_fake_spi.start_ret = -EIO;
  pbl_test_assert_eq(pbl_spi_mem_exec_op(s_flash, &op), -EIO);
  pbl_test_assert_eq(buf[0], 0x55);
}

PBL_TEST(spi_mem_spi, unsupported_op_not_sent) {
  struct pbl_spi_mem_op op = OP(0xeb, 3, 0, 0, PBL_SPI_MEM_DATA_IN, 4);

  op.data.buswidth = 4;
  pbl_test_assert_eq(pbl_spi_mem_exec_op(s_flash, &op), -ENOTSUP);
  pbl_test_assert_eq(s_fake_spi.starts, 0);
}
