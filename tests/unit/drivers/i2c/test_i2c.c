/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/i2c/driver.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/sem.h>
#include <pbl/util/misc.h>

#include <fake_mutex.h>
#include <pbl_test.h>

/* Kernel timer: started, stopped and fired by hand. */
static struct pbl_timer *s_timer;
static bool s_timer_active;

void pbl_timer_init(struct pbl_timer *timer, pbl_timer_fn_t fn) {
  timer->fn = fn;
  s_timer = timer;
}

void pbl_timer_start(struct pbl_timer *timer, pbl_timeout_t delay) {
  s_timer_active = true;
}

void pbl_timer_stop(struct pbl_timer *timer) {
  s_timer_active = false;
}

bool pbl_timer_is_active(const struct pbl_timer *timer) {
  return s_timer_active;
}

/* What the tick interrupt does when the timer expires. */
static void prv_expire(void) {
  s_timer_active = false;
  s_timer->fn(s_timer);
}

/* Fake controller: records what the class asks of it. */
static bool s_enabled;
static int s_enables;
static int s_disables;
static int s_aborts;
static int s_starts;
static uint16_t s_addr;
static int s_start_ret;
static int s_gets;
static int s_puts;
static int s_get_ret;

static int prv_init(const struct pbl_i2c_bus *bus) {
  return 0;
}

static int prv_bus_get(const struct pbl_i2c_bus *bus) {
  if (s_get_ret == 0) {
    s_gets++;
  }
  return s_get_ret;
}

static void prv_bus_put(const struct pbl_i2c_bus *bus) {
  pbl_test_assert(!s_enabled);
  s_puts++;
}

static void prv_enable(const struct pbl_i2c_bus *bus) {
  s_enabled = true;
  s_enables++;
}

static void prv_disable(const struct pbl_i2c_bus *bus) {
  s_enabled = false;
  s_disables++;
}

static int prv_start(const struct pbl_i2c_bus *bus, uint16_t addr, struct pbl_i2c_msg *msgs,
                     uint8_t num_msgs) {
  pbl_test_assert(s_enabled);
  s_starts++;
  s_addr = addr;
  return s_start_ret;
}

static void prv_abort(const struct pbl_i2c_bus *bus) {
  s_aborts++;
}

static const struct pbl_i2c_bus_ops s_ops = {
  .init = prv_init,
  .get = prv_bus_get,
  .put = prv_bus_put,
  .enable = prv_enable,
  .disable = prv_disable,
  .start = prv_start,
  .abort = prv_abort,
};

PBL_I2C_BUS_STATE_DEFINE(s_bus);
static const struct pbl_i2c_bus s_bus = PBL_I2C_BUS_INIT(s_bus, "i2c", nullptr, &s_ops);
PBL_DEVICE_REGISTER(s_bus, &s_bus.dev);

static const struct pbl_i2c_dev s_dev_a = PBL_I2C_DEV(&s_bus, 0x0a);
static const struct pbl_i2c_dev s_dev_b = PBL_I2C_DEV(&s_bus, 0x0b);

/* A blocking transfer waits here: the controller completes what is queued meanwhile. */
static int s_sync_status;
static bool s_sync_done;

void pbl_sem_give(struct pbl_sem *s) {
  s_sync_done = true;
}

int pbl_sem_take(struct pbl_sem *s, pbl_timeout_t timeout) {
  while (!s_sync_done) {
    pbl_i2c_bus_complete(&s_bus, s_sync_status);
  }
  s_sync_done = false;
  return 0;
}

struct xfer {
  struct pbl_i2c_async async;
  struct pbl_i2c_msg msg;
  uint8_t data;
  int done;
  int status;
  struct xfer *chain;
};

static struct xfer s_a;
static struct xfer s_b;
static struct xfer s_c;
static int s_num_done;

static int prv_queue(struct xfer *xfer, const struct pbl_i2c_dev *dev);

static void prv_done(struct pbl_i2c_async *async, int status) {
  struct xfer *xfer = PBL_CONTAINER_OF(async, struct xfer, async);

  xfer->done++;
  xfer->status = status;
  s_num_done++;
  if (xfer->chain != nullptr) {
    pbl_test_assert_eq(prv_queue(xfer->chain, &s_dev_b), 0);
  }
}

static int prv_queue(struct xfer *xfer, const struct pbl_i2c_dev *dev) {
  xfer->msg = (struct pbl_i2c_msg){.buf = &xfer->data, .len = 1U, .flags = PBL_I2C_MSG_WRITE};
  xfer->async = (struct pbl_i2c_async){
    .dev = dev,
    .msgs = &xfer->msg,
    .num_msgs = 1U,
    .done = prv_done,
  };

  return pbl_i2c_transfer_async(&xfer->async);
}

PBL_TEST_SETUP(i2c) {
  pbl_test_assert_eq(pbl_device_init(&s_bus.dev), 0);
  s_timer_active = false;
  s_enabled = false;
  s_enables = 0;
  s_disables = 0;
  s_aborts = 0;
  s_starts = 0;
  s_start_ret = 0;
  s_gets = 0;
  s_puts = 0;
  s_get_ret = 0;
  s_sync_status = 0;
  s_sync_done = false;
  s_a = (struct xfer){0};
  s_b = (struct xfer){0};
  s_c = (struct xfer){0};
  s_num_done = 0;
}

PBL_TEST(i2c, transfers_run_one_at_a_time_in_order) {
  pbl_test_assert_eq(prv_queue(&s_a, &s_dev_a), 0);
  pbl_test_assert_eq(prv_queue(&s_b, &s_dev_b), 0);
  pbl_test_assert_eq(s_starts, 1);
  pbl_test_assert_eq(s_addr, 0x0a);
  pbl_test_assert(s_timer_active);

  pbl_i2c_bus_complete(&s_bus, 0);
  pbl_test_assert_eq(s_a.done, 1);
  pbl_test_assert_eq(s_b.done, 0);
  pbl_test_assert_eq(s_starts, 2);
  pbl_test_assert_eq(s_addr, 0x0b);

  pbl_i2c_bus_complete(&s_bus, -EIO);
  pbl_test_assert_eq(s_b.done, 1);
  pbl_test_assert_eq(s_a.status, 0);
  pbl_test_assert_eq(s_b.status, -EIO);
  pbl_test_assert(!s_timer_active);
}

PBL_TEST(i2c, controller_is_powered_while_transfers_are_queued) {
  pbl_test_assert_eq(prv_queue(&s_a, &s_dev_a), 0);
  pbl_test_assert_eq(prv_queue(&s_b, &s_dev_b), 0);
  pbl_i2c_bus_complete(&s_bus, 0);
  pbl_test_assert(s_enabled);

  pbl_i2c_bus_complete(&s_bus, 0);
  pbl_test_assert(!s_enabled);
  pbl_test_assert_eq(s_enables, 1);
  pbl_test_assert_eq(s_disables, 1);
}

PBL_TEST(i2c, a_transfer_queued_from_a_callback_goes_behind_the_pending_ones) {
  s_a.chain = &s_c;
  pbl_test_assert_eq(prv_queue(&s_a, &s_dev_a), 0);
  pbl_test_assert_eq(prv_queue(&s_b, &s_dev_a), 0);

  pbl_i2c_bus_complete(&s_bus, 0);
  pbl_test_assert(s_enabled);
  pbl_i2c_bus_complete(&s_bus, 0);
  pbl_test_assert_eq(s_b.done, 1);
  pbl_test_assert_eq(s_c.done, 0);
  pbl_i2c_bus_complete(&s_bus, 0);
  pbl_test_assert_eq(s_c.done, 1);
  pbl_test_assert_eq(s_enables, 1);
  pbl_test_assert(!s_enabled);
}

PBL_TEST(i2c, a_transfer_the_controller_rejects_fails_and_the_next_runs) {
  pbl_test_assert_eq(prv_queue(&s_a, &s_dev_a), 0);
  pbl_test_assert_eq(prv_queue(&s_b, &s_dev_b), 0);
  pbl_test_assert_eq(prv_queue(&s_c, &s_dev_b), 0);

  s_start_ret = -ENOTSUP;
  pbl_i2c_bus_complete(&s_bus, 0);
  pbl_test_assert_eq(s_b.status, -ENOTSUP);
  pbl_test_assert_eq(s_c.status, -ENOTSUP);
  pbl_test_assert_eq(s_num_done, 3);
  pbl_test_assert(!s_enabled);
  pbl_test_assert(!s_timer_active);
}

PBL_TEST(i2c, a_transfer_that_does_not_finish_times_out) {
  pbl_test_assert_eq(prv_queue(&s_a, &s_dev_a), 0);
  pbl_test_assert_eq(prv_queue(&s_b, &s_dev_b), 0);

  prv_expire();
  pbl_test_assert_eq(s_aborts, 1);
  pbl_test_assert_eq(s_a.status, -ETIMEDOUT);
  pbl_test_assert_eq(s_starts, 2);
  pbl_test_assert(s_timer_active);

  /* The aborted transfer never completes; this is the next one. */
  pbl_i2c_bus_complete(&s_bus, 0);
  pbl_test_assert_eq(s_b.done, 1);
  pbl_test_assert_eq(s_b.status, 0);
}

PBL_TEST(i2c, a_timeout_racing_a_completion_spares_the_next_transfer) {
  pbl_test_assert_eq(prv_queue(&s_a, &s_dev_a), 0);
  pbl_test_assert_eq(prv_queue(&s_b, &s_dev_b), 0);

  /* The timer expired, then the first transfer completed before its callback ran. */
  pbl_i2c_bus_complete(&s_bus, 0);
  s_timer->fn(s_timer);
  pbl_test_assert_eq(s_aborts, 0);
  pbl_test_assert_eq(s_b.done, 0);

  pbl_i2c_bus_complete(&s_bus, 0);
  pbl_test_assert_eq(s_b.status, 0);

  /* And with nothing in flight. */
  s_timer->fn(s_timer);
  pbl_test_assert_eq(s_aborts, 0);
}

PBL_TEST(i2c, a_completion_with_nothing_in_flight_is_ignored) {
  pbl_i2c_bus_complete(&s_bus, 0);
  pbl_test_assert_eq(s_num_done, 0);
  pbl_test_assert_eq(s_disables, 0);
}

PBL_TEST(i2c, invalid_messages_are_not_queued) {
  s_a.msg = (struct pbl_i2c_msg){
    .buf = &s_a.data,
    .len = 1U,
    .flags = PBL_I2C_MSG_WRITE | PBL_I2C_MSG_NOSTART
  };
  s_a.async =
      (struct pbl_i2c_async){.dev = &s_dev_a, .msgs = &s_a.msg, .num_msgs = 1U, .done = prv_done};
  pbl_test_assert_eq(pbl_i2c_transfer_async(&s_a.async), -EINVAL);

  s_a.async.num_msgs = 0U;
  pbl_test_assert_eq(pbl_i2c_transfer_async(&s_a.async), -EINVAL);
  pbl_test_assert_eq(s_starts, 0);
  pbl_test_assert_eq(s_num_done, 0);
}

PBL_TEST(i2c, blocking_transfers_return_the_outcome) {
  uint8_t data = 0U;

  pbl_test_assert_eq(pbl_i2c_write(&s_dev_a, &data, 1U), 0);
  pbl_test_assert_eq(s_addr, 0x0a);
  pbl_test_assert(!s_enabled);

  s_sync_status = -ENXIO;
  pbl_test_assert_eq(pbl_i2c_write(&s_dev_b, &data, 1U), -ENXIO);
  pbl_test_assert_eq(s_addr, 0x0b);

  s_start_ret = -ENOTSUP;
  pbl_test_assert_eq(pbl_i2c_write(&s_dev_b, &data, 1U), -ENOTSUP);
  pbl_test_assert_eq(s_enables, s_disables);
}

PBL_TEST(i2c, blocking_transfers_wait_behind_queued_ones) {
  uint8_t data = 0U;

  pbl_test_assert_eq(prv_queue(&s_a, &s_dev_a), 0);

  /* Waiting completes the queued transfer, which starts the blocking one. */
  s_sync_status = -EIO;
  pbl_test_assert_eq(pbl_i2c_write(&s_dev_b, &data, 1U), -EIO);
  pbl_test_assert_eq(s_a.done, 1);
  pbl_test_assert_eq(s_a.status, -EIO);
}

PBL_TEST(i2c, the_bus_is_on_while_it_has_users) {
  uint8_t data = 0U;

  pbl_test_assert_eq(pbl_i2c_write(&s_dev_a, &data, 1U), 0);
  pbl_test_assert_eq(s_gets, 1);
  pbl_test_assert_eq(s_puts, 1);

  pbl_test_assert_eq(pbl_i2c_get(&s_bus), 0);
  pbl_test_assert_eq(pbl_i2c_write(&s_dev_a, &data, 1U), 0);
  pbl_test_assert_eq(pbl_i2c_write(&s_dev_b, &data, 1U), 0);
  pbl_test_assert_eq(s_gets, 2);
  pbl_test_assert_eq(s_puts, 1);
  pbl_i2c_put(&s_bus);
  pbl_test_assert_eq(s_puts, 2);
}

PBL_TEST(i2c, a_bus_that_does_not_turn_on_fails_the_transfer) {
  uint8_t data = 0U;

  s_get_ret = -EIO;
  pbl_test_assert_eq(pbl_i2c_write(&s_dev_a, &data, 1U), -EIO);
  pbl_test_assert_eq(s_starts, 0);
  pbl_test_assert_eq(s_puts, 0);

  s_get_ret = 0;
  pbl_test_assert_eq(pbl_i2c_write(&s_dev_a, &data, 1U), 0);
  pbl_test_assert_eq(s_gets, s_puts);
}
