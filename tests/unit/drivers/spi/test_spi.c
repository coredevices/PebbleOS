/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_spi_bus.h"

#include <errno.h>

#include <pbl/drivers/spi/driver.h>

#include <pbl_test.h>

static const struct pbl_spi_dev s_dev = PBL_SPI_DEV(&s_bus, 0, 1000000, PBL_SPI_MODE_0);
static const struct pbl_spi_dev s_dev_cs_high =
    PBL_SPI_DEV(&s_bus, 1, 1000000, PBL_SPI_MODE_0 | PBL_SPI_CS_HIGH);
static const struct pbl_spi_dev s_dev_bad_cs = PBL_SPI_DEV(&s_bus, 2, 1000000, PBL_SPI_MODE_0);

static int s_cb_calls;
static int s_cb_status;
static void *s_cb_arg;

static void prv_cb(int status, void *arg) {
  // The bus is free again by the time the caller hears back
  pbl_test_assert_eq(fake_spi_lock_count(), 1);
  pbl_test_assert(!s_fake_spi.enabled);
  s_cb_calls++;
  s_cb_status = status;
  s_cb_arg = arg;
}

static void prv_assert_idle(void) {
  pbl_test_assert_eq(fake_spi_lock_count(), 1);
  pbl_test_assert(!s_fake_spi.enabled);
  pbl_test_assert(!s_fake_spi.pending);
  pbl_test_assert(s_fake_spi.cs_level[0]);
  pbl_test_assert(!s_fake_spi.cs_level[1]);
}

PBL_TEST_SETUP(spi) {
  fake_spi_reset();
  s_cb_calls = 0;
  s_cb_status = 1;
  s_cb_arg = nullptr;
}

static void prv_up(void) {
  pbl_test_assert_eq(pbl_device_init(&s_bus.dev), 0);
  pbl_test_assert_eq(pbl_spi_setup(&s_dev), 0);
  pbl_test_assert_eq(pbl_spi_setup(&s_dev_cs_high), 0);
}

PBL_TEST(spi, init) {
  pbl_test_assert_eq(pbl_device_init(&s_bus.dev), 0);
  pbl_test_assert_eq(s_fake_spi.inits, 1);
  pbl_test_assert_eq(fake_spi_lock_count(), 1);
}

PBL_TEST(spi, init_failure) {
  struct pbl_spi_xfer xfer = {.len = 1};

  s_fake_spi.init_ret = -EIO;
  pbl_test_assert_eq(pbl_device_init(&s_bus.dev), -EIO);
  pbl_test_assert_eq(pbl_spi_setup(&s_dev), -ENODEV);
  pbl_test_assert_eq(pbl_spi_transfer(&s_dev, &xfer, 1), -ENODEV);
  pbl_test_assert_eq(s_fake_spi.configures, 0);
}

PBL_TEST(spi, setup_drives_cs_inactive) {
  prv_up();
  pbl_test_assert_eq(s_fake_spi.cs_flags[0], PBL_GPIO_OUTPUT_HIGH);
  pbl_test_assert_eq(s_fake_spi.cs_flags[1], PBL_GPIO_OUTPUT_LOW);
  pbl_test_assert_eq(s_fake_spi.configures, 2);
  pbl_test_assert_ptr_eq(s_fake_spi.configured, &s_dev_cs_high);
  pbl_test_assert_eq(fake_spi_lock_count(), 1);
}

PBL_TEST(spi, released_cs_is_not_driven) {
  prv_up();
  pbl_test_assert_eq(pbl_spi_cs_release(&s_dev), 0);
  pbl_test_assert_eq(s_fake_spi.cs_flags[0], PBL_GPIO_INPUT);
  pbl_test_assert_eq(s_fake_spi.cs_flags[1], PBL_GPIO_OUTPUT_LOW);

  pbl_test_assert_eq(pbl_spi_setup(&s_dev), 0);
  pbl_test_assert_eq(s_fake_spi.cs_flags[0], PBL_GPIO_OUTPUT_HIGH);

  pbl_test_assert_eq(pbl_spi_cs_release(&s_dev_bad_cs), -EINVAL);
}

PBL_TEST(spi, setup_errors) {
  pbl_test_assert_eq(pbl_device_init(&s_bus.dev), 0);

  pbl_test_assert_eq(pbl_spi_setup(&s_dev_bad_cs), -EINVAL);
  pbl_test_assert_eq(s_fake_spi.configures, 0);

  s_fake_spi.configure_ret = -ENOTSUP;
  pbl_test_assert_eq(pbl_spi_setup(&s_dev), -ENOTSUP);
  pbl_test_assert_eq(fake_spi_lock_count(), 1);
  pbl_test_assert_eq(s_fake_spi.cs_flags[0], 0);

  s_fake_spi.configure_ret = 0;
  s_fake_spi.gpio_init_ret = -ENODEV;
  pbl_test_assert_eq(pbl_spi_setup(&s_dev), -ENODEV);
  pbl_test_assert_eq(s_fake_spi.cs_flags[0], 0);

  s_fake_spi.gpio_init_ret = 0;
  s_fake_spi.gpio_configure_ret = -EIO;
  pbl_test_assert_eq(pbl_spi_setup(&s_dev), -EIO);
}

PBL_TEST(spi, transfer) {
  static const uint8_t cmd[] = {0x9f};
  static const uint8_t wire[] = {0xaa, 0xc8, 0x40, 0x19};
  uint8_t id[3] = {0};
  struct pbl_spi_xfer xfers[] = {
    {.tx_buf = cmd, .len = sizeof(cmd)},
    {.rx_buf = id, .len = sizeof(id)},
  };
  static const uint8_t expected_tx[] = {0x9f, 0, 0, 0};

  prv_up();
  s_fake_spi.rx = wire;

  pbl_test_assert_eq(pbl_spi_transfer(&s_dev, xfers, 2), 0);
  pbl_test_assert_eq(s_fake_spi.starts, 2);
  pbl_test_assert_eq(s_fake_spi.lens[0], 1);
  pbl_test_assert_eq(s_fake_spi.lens[1], 3);
  pbl_test_assert_mem_eq(s_fake_spi.tx, expected_tx, sizeof(expected_tx));
  pbl_test_assert_mem_eq(id, &wire[1], sizeof(id));
  pbl_test_assert_eq(s_fake_spi.enables, 1);
  pbl_test_assert_eq(s_fake_spi.disables, 1);
  pbl_test_assert_ptr_eq(s_fake_spi.configured, &s_dev);
  prv_assert_idle();
}

PBL_TEST(spi, transfer_cs_high) {
  struct pbl_spi_xfer xfer = {.len = 2};

  prv_up();
  pbl_test_assert_eq(pbl_spi_transfer(&s_dev_cs_high, &xfer, 1), 0);
  pbl_test_assert_eq(s_fake_spi.starts, 1);
  prv_assert_idle();
}

PBL_TEST(spi, transfer_invalid) {
  struct pbl_spi_xfer xfers[] = {{.len = 1}, {.len = 0}};

  prv_up();
  pbl_test_assert_eq(pbl_spi_transfer(&s_dev, xfers, 0), -EINVAL);
  pbl_test_assert_eq(pbl_spi_transfer(&s_dev, xfers, 2), -EINVAL);
  pbl_test_assert_eq(pbl_spi_transfer(&s_dev_bad_cs, xfers, 1), -EINVAL);
  pbl_test_assert_eq(s_fake_spi.starts, 0);
  prv_assert_idle();
}

PBL_TEST(spi, transfer_configure_error) {
  struct pbl_spi_xfer xfer = {.len = 1};

  prv_up();
  s_fake_spi.configure_ret = -ENOTSUP;
  pbl_test_assert_eq(pbl_spi_transfer(&s_dev, &xfer, 1), -ENOTSUP);
  pbl_test_assert_eq(s_fake_spi.enables, 0);
  prv_assert_idle();
}

PBL_TEST(spi, transfer_start_error) {
  struct pbl_spi_xfer xfer = {.len = 1};

  prv_up();
  s_fake_spi.start_fail_at = 1;
  s_fake_spi.start_ret = -EIO;
  pbl_test_assert_eq(pbl_spi_transfer(&s_dev, &xfer, 1), -EIO);
  pbl_test_assert_eq(s_fake_spi.disables, 1);
  prv_assert_idle();
}

PBL_TEST(spi, transfer_fails_midway) {
  struct pbl_spi_xfer xfers[] = {{.len = 1}, {.len = 1}, {.len = 1}};

  prv_up();
  s_fake_spi.xfer_status = -EIO;
  pbl_test_assert_eq(pbl_spi_transfer(&s_dev, xfers, 3), -EIO);
  pbl_test_assert_eq(s_fake_spi.starts, 1);
  prv_assert_idle();
}

PBL_TEST(spi, next_start_fails) {
  struct pbl_spi_xfer xfers[] = {{.len = 1}, {.len = 1}, {.len = 1}};

  prv_up();
  s_fake_spi.start_fail_at = 2;
  s_fake_spi.start_ret = -EBUSY;
  pbl_test_assert_eq(pbl_spi_transfer(&s_dev, xfers, 3), -EBUSY);
  pbl_test_assert_eq(s_fake_spi.starts, 2);
  prv_assert_idle();
}

PBL_TEST(spi, async) {
  struct pbl_spi_xfer xfers[] = {{.len = 1}, {.len = 2}};
  int arg;

  prv_up();
  pbl_test_assert_eq(pbl_spi_transfer_async(&s_dev_cs_high, xfers, 2, prv_cb, &arg), 0);
  pbl_test_assert_eq(fake_spi_lock_count(), 0);
  pbl_test_assert(s_fake_spi.cs_level[1]);
  pbl_test_assert_eq(s_cb_calls, 0);

  prv_fake_spi_finish();
  pbl_test_assert_eq(s_fake_spi.starts, 2);
  pbl_test_assert_eq(s_cb_calls, 0);

  prv_fake_spi_finish();
  pbl_test_assert_eq(s_cb_calls, 1);
  pbl_test_assert_eq(s_cb_status, 0);
  pbl_test_assert_ptr_eq(s_cb_arg, &arg);
  prv_assert_idle();
}

PBL_TEST(spi, async_start_error_skips_callback) {
  struct pbl_spi_xfer xfer = {.len = 1};

  prv_up();
  s_fake_spi.start_fail_at = 1;
  s_fake_spi.start_ret = -EIO;
  pbl_test_assert_eq(pbl_spi_transfer_async(&s_dev, &xfer, 1, prv_cb, nullptr), -EIO);
  pbl_test_assert_eq(s_cb_calls, 0);
  prv_assert_idle();
}

PBL_TEST(spi, async_not_ready) {
  struct pbl_spi_xfer xfer = {.len = 1};

  pbl_test_assert_eq(pbl_spi_transfer_async(&s_dev, &xfer, 1, prv_cb, nullptr), -ENODEV);
  pbl_test_assert_eq(s_cb_calls, 0);
}
