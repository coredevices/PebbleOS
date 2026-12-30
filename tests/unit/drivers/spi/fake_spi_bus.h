/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <errno.h>
#include <string.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/spi/driver.h>
#include <pbl/kernel/sem.h>

#include <pbl_test.h>

//! SPI controller fake: a started transfer completes when a semaphore take would block, as the
//! controller interrupt would while the caller waits.

#define FAKE_SPI_NUM_CS    2
#define FAKE_SPI_MAX_SEMS  4
#define FAKE_SPI_MAX_XFERS 8
#define FAKE_SPI_LOG_SIZE  512

struct fake_spi {
  // Chip select GPIOs
  int gpio_init_ret;
  int gpio_configure_ret;
  uint32_t cs_flags[FAKE_SPI_NUM_CS];
  bool cs_level[FAKE_SPI_NUM_CS];
  // Controller
  int init_ret;
  int inits;
  int configure_ret;
  int configures;
  const struct pbl_spi_dev *configured;
  bool enabled;
  int enables;
  int disables;
  int start_ret;
  int start_fail_at;
  int starts;
  uint32_t lens[FAKE_SPI_MAX_XFERS];
  bool pending;
  int xfer_status;
  // Data on the wire
  uint8_t tx[FAKE_SPI_LOG_SIZE];
  size_t tx_len;
  const uint8_t *rx;
  size_t rx_pos;
};

static struct fake_spi s_fake_spi;

static struct {
  const struct pbl_sem *sem;
  uint32_t count;
} s_fake_spi_sems[FAKE_SPI_MAX_SEMS];

PBL_SPI_BUS_STATE_DEFINE(s_bus, PBL_GPIO(nullptr, 0, 0), PBL_GPIO(nullptr, 1, 0));
static const struct pbl_spi_bus s_bus;

int pbl_gpio_init(const struct pbl_gpio *gpio) {
  return s_fake_spi.gpio_init_ret;
}

int pbl_gpio_configure(const struct pbl_gpio *gpio, uint32_t flags) {
  if (s_fake_spi.gpio_configure_ret != 0) {
    return s_fake_spi.gpio_configure_ret;
  }
  s_fake_spi.cs_flags[gpio->pin] = flags;
  s_fake_spi.cs_level[gpio->pin] = (flags & PBL_GPIO_OUTPUT_INIT_HIGH) != 0U;
  return 0;
}

int pbl_gpio_set_raw(const struct pbl_gpio *gpio, bool level) {
  s_fake_spi.cs_level[gpio->pin] = level;
  return 0;
}

static uint32_t *prv_fake_spi_sem_count(const struct pbl_sem *s) {
  for (int i = 0; i < FAKE_SPI_MAX_SEMS; i++) {
    if (s_fake_spi_sems[i].sem == s) {
      return &s_fake_spi_sems[i].count;
    }
  }
  pbl_test_fail("unknown semaphore");
  return nullptr;
}

void pbl_sem_init(struct pbl_sem *s, uint32_t initial, uint32_t limit) {
  s->initial = initial;
  s->limit = limit;
  for (int i = 0; i < FAKE_SPI_MAX_SEMS; i++) {
    if (s_fake_spi_sems[i].sem == nullptr || s_fake_spi_sems[i].sem == s) {
      s_fake_spi_sems[i].sem = s;
      s_fake_spi_sems[i].count = initial;
      return;
    }
  }
  pbl_test_fail("too many semaphores");
}

void pbl_sem_deinit(struct pbl_sem *s) {
  for (int i = 0; i < FAKE_SPI_MAX_SEMS; i++) {
    if (s_fake_spi_sems[i].sem == s) {
      s_fake_spi_sems[i].sem = nullptr;
    }
  }
}

static void prv_fake_spi_finish(void) {
  s_fake_spi.pending = false;
  pbl_spi_bus_complete(&s_bus, s_fake_spi.xfer_status);
}

int pbl_sem_take(struct pbl_sem *s, pbl_timeout_t timeout) {
  uint32_t *count = prv_fake_spi_sem_count(s);

  while (*count == 0U) {
    if (!s_fake_spi.pending) {
      return -EAGAIN;
    }
    prv_fake_spi_finish();
  }
  (*count)--;
  return 0;
}

void pbl_sem_give(struct pbl_sem *s) {
  uint32_t *count = prv_fake_spi_sem_count(s);

  if (*count < s->limit) {
    (*count)++;
  }
}

static uint32_t fake_spi_lock_count(void) {
  return *prv_fake_spi_sem_count(&s_bus_spi_state.lock);
}

static bool prv_fake_spi_cs_active(const struct pbl_spi_dev *dev) {
  return s_fake_spi.cs_level[dev->cs] == ((dev->mode & PBL_SPI_CS_HIGH) != 0U);
}

static int prv_fake_spi_init(const struct pbl_spi_bus *bus) {
  s_fake_spi.inits++;
  return s_fake_spi.init_ret;
}

static int prv_fake_spi_configure(const struct pbl_spi_bus *bus, const struct pbl_spi_dev *dev) {
  pbl_test_assert_eq(fake_spi_lock_count(), 0);
  s_fake_spi.configures++;
  s_fake_spi.configured = dev;
  return s_fake_spi.configure_ret;
}

static void prv_fake_spi_enable(const struct pbl_spi_bus *bus) {
  s_fake_spi.enabled = true;
  s_fake_spi.enables++;
}

static void prv_fake_spi_disable(const struct pbl_spi_bus *bus) {
  s_fake_spi.enabled = false;
  s_fake_spi.disables++;
}

static int prv_fake_spi_start(const struct pbl_spi_bus *bus, const struct pbl_spi_xfer *xfer) {
  const uint8_t *tx = xfer->tx_buf;
  uint8_t *rx = xfer->rx_buf;

  pbl_test_assert(s_fake_spi.enabled);
  pbl_test_assert(!s_fake_spi.pending);
  pbl_test_assert(prv_fake_spi_cs_active(bus->state->dev));
  pbl_test_assert_eq(fake_spi_lock_count(), 0);

  s_fake_spi.starts++;
  if (s_fake_spi.starts == s_fake_spi.start_fail_at) {
    return s_fake_spi.start_ret;
  }
  pbl_test_assert_le(s_fake_spi.starts, FAKE_SPI_MAX_XFERS);
  s_fake_spi.lens[s_fake_spi.starts - 1] = xfer->len;

  for (uint32_t i = 0; i < xfer->len; i++) {
    pbl_test_assert_lt(s_fake_spi.tx_len, FAKE_SPI_LOG_SIZE);
    s_fake_spi.tx[s_fake_spi.tx_len++] = (tx != nullptr) ? tx[i] : 0U;
    if (rx != nullptr) {
      rx[i] = (s_fake_spi.rx != nullptr) ? s_fake_spi.rx[s_fake_spi.rx_pos] : 0U;
    }
    s_fake_spi.rx_pos++;
  }

  s_fake_spi.pending = true;
  return 0;
}

static const struct pbl_spi_bus_ops s_fake_spi_ops = {
  .init = prv_fake_spi_init,
  .configure = prv_fake_spi_configure,
  .enable = prv_fake_spi_enable,
  .disable = prv_fake_spi_disable,
  .start = prv_fake_spi_start,
};

static const struct pbl_spi_bus s_bus = PBL_SPI_BUS_INIT(s_bus, "spi", nullptr, &s_fake_spi_ops);

static void fake_spi_reset(void) {
  s_bus_device_state = (struct pbl_device_state){0};
  s_fake_spi = (struct fake_spi){0};
  memset(s_fake_spi_sems, 0, sizeof(s_fake_spi_sems));
}
