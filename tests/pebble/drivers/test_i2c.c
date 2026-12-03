/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/i2c/driver.h>
#include <pbl/kernel/cache.h>
#include <pbl/util/misc.h>

#include <clar.h>
#include <fake_mutex.h>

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

static int prv_init(const struct pbl_i2c_bus *bus) {
  return 0;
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
  cl_assert(s_enabled);
  s_starts++;
  s_addr = addr;
  return s_start_ret;
}

static void prv_abort(const struct pbl_i2c_bus *bus) {
  s_aborts++;
}

static const struct pbl_i2c_bus_ops s_ops = {
  .init = prv_init,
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
    cl_assert_equal_i(prv_queue(xfer->chain, &s_dev_b), 0);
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

void test_i2c__initialize(void) {
  cl_assert_equal_i(pbl_device_init(&s_bus.dev), 0);
  s_timer_active = false;
  s_enabled = false;
  s_enables = 0;
  s_disables = 0;
  s_aborts = 0;
  s_starts = 0;
  s_start_ret = 0;
  s_sync_status = 0;
  s_sync_done = false;
  s_a = (struct xfer){0};
  s_b = (struct xfer){0};
  s_c = (struct xfer){0};
  s_num_done = 0;
}

void test_i2c__cleanup(void) {
  fake_mutex_reset(true /* assert_all_unlocked */);
}

void test_i2c__transfers_run_one_at_a_time_in_order(void) {
  cl_assert_equal_i(prv_queue(&s_a, &s_dev_a), 0);
  cl_assert_equal_i(prv_queue(&s_b, &s_dev_b), 0);
  cl_assert_equal_i(s_starts, 1);
  cl_assert_equal_i(s_addr, 0x0a);
  cl_assert(s_timer_active);

  pbl_i2c_bus_complete(&s_bus, 0);
  cl_assert_equal_i(s_a.done, 1);
  cl_assert_equal_i(s_b.done, 0);
  cl_assert_equal_i(s_starts, 2);
  cl_assert_equal_i(s_addr, 0x0b);

  pbl_i2c_bus_complete(&s_bus, -EIO);
  cl_assert_equal_i(s_b.done, 1);
  cl_assert_equal_i(s_a.status, 0);
  cl_assert_equal_i(s_b.status, -EIO);
  cl_assert(!s_timer_active);
}

void test_i2c__controller_is_powered_while_transfers_are_queued(void) {
  cl_assert_equal_i(prv_queue(&s_a, &s_dev_a), 0);
  cl_assert_equal_i(prv_queue(&s_b, &s_dev_b), 0);
  pbl_i2c_bus_complete(&s_bus, 0);
  cl_assert(s_enabled);

  pbl_i2c_bus_complete(&s_bus, 0);
  cl_assert(!s_enabled);
  cl_assert_equal_i(s_enables, 1);
  cl_assert_equal_i(s_disables, 1);
}

void test_i2c__a_transfer_queued_from_a_callback_goes_behind_the_pending_ones(void) {
  s_a.chain = &s_c;
  cl_assert_equal_i(prv_queue(&s_a, &s_dev_a), 0);
  cl_assert_equal_i(prv_queue(&s_b, &s_dev_a), 0);

  pbl_i2c_bus_complete(&s_bus, 0);
  cl_assert(s_enabled);
  pbl_i2c_bus_complete(&s_bus, 0);
  cl_assert_equal_i(s_b.done, 1);
  cl_assert_equal_i(s_c.done, 0);
  pbl_i2c_bus_complete(&s_bus, 0);
  cl_assert_equal_i(s_c.done, 1);
  cl_assert_equal_i(s_enables, 1);
  cl_assert(!s_enabled);
}

void test_i2c__a_transfer_the_controller_rejects_fails_and_the_next_runs(void) {
  cl_assert_equal_i(prv_queue(&s_a, &s_dev_a), 0);
  cl_assert_equal_i(prv_queue(&s_b, &s_dev_b), 0);
  cl_assert_equal_i(prv_queue(&s_c, &s_dev_b), 0);

  s_start_ret = -ENOTSUP;
  pbl_i2c_bus_complete(&s_bus, 0);
  cl_assert_equal_i(s_b.status, -ENOTSUP);
  cl_assert_equal_i(s_c.status, -ENOTSUP);
  cl_assert_equal_i(s_num_done, 3);
  cl_assert(!s_enabled);
  cl_assert(!s_timer_active);
}

void test_i2c__a_transfer_that_does_not_finish_times_out(void) {
  cl_assert_equal_i(prv_queue(&s_a, &s_dev_a), 0);
  cl_assert_equal_i(prv_queue(&s_b, &s_dev_b), 0);

  prv_expire();
  cl_assert_equal_i(s_aborts, 1);
  cl_assert_equal_i(s_a.status, -ETIMEDOUT);
  cl_assert_equal_i(s_starts, 2);
  cl_assert(s_timer_active);

  /* The aborted transfer never completes; this is the next one. */
  pbl_i2c_bus_complete(&s_bus, 0);
  cl_assert_equal_i(s_b.done, 1);
  cl_assert_equal_i(s_b.status, 0);
}

void test_i2c__a_timeout_racing_a_completion_spares_the_next_transfer(void) {
  cl_assert_equal_i(prv_queue(&s_a, &s_dev_a), 0);
  cl_assert_equal_i(prv_queue(&s_b, &s_dev_b), 0);

  /* The timer expired, then the first transfer completed before its callback ran. */
  pbl_i2c_bus_complete(&s_bus, 0);
  s_timer->fn(s_timer);
  cl_assert_equal_i(s_aborts, 0);
  cl_assert_equal_i(s_b.done, 0);

  pbl_i2c_bus_complete(&s_bus, 0);
  cl_assert_equal_i(s_b.status, 0);

  /* And with nothing in flight. */
  s_timer->fn(s_timer);
  cl_assert_equal_i(s_aborts, 0);
}

void test_i2c__a_completion_with_nothing_in_flight_is_ignored(void) {
  pbl_i2c_bus_complete(&s_bus, 0);
  cl_assert_equal_i(s_num_done, 0);
  cl_assert_equal_i(s_disables, 0);
}

void test_i2c__invalid_messages_are_not_queued(void) {
  s_a.msg = (struct pbl_i2c_msg){
    .buf = &s_a.data,
    .len = 1U,
    .flags = PBL_I2C_MSG_WRITE | PBL_I2C_MSG_NOSTART
  };
  s_a.async =
      (struct pbl_i2c_async){.dev = &s_dev_a, .msgs = &s_a.msg, .num_msgs = 1U, .done = prv_done};
  cl_assert_equal_i(pbl_i2c_transfer_async(&s_a.async), -EINVAL);

  s_a.async.num_msgs = 0U;
  cl_assert_equal_i(pbl_i2c_transfer_async(&s_a.async), -EINVAL);
  cl_assert_equal_i(s_starts, 0);
  cl_assert_equal_i(s_num_done, 0);
}

void test_i2c__blocking_transfers_return_the_outcome(void) {
  uint8_t data = 0U;

  cl_assert_equal_i(pbl_i2c_write(&s_dev_a, &data, 1U), 0);
  cl_assert_equal_i(s_addr, 0x0a);
  cl_assert(!s_enabled);

  s_sync_status = -ENXIO;
  cl_assert_equal_i(pbl_i2c_write(&s_dev_b, &data, 1U), -ENXIO);
  cl_assert_equal_i(s_addr, 0x0b);

  s_start_ret = -ENOTSUP;
  cl_assert_equal_i(pbl_i2c_write(&s_dev_b, &data, 1U), -ENOTSUP);
  cl_assert_equal_i(s_enables, s_disables);
}

void test_i2c__blocking_transfers_wait_behind_queued_ones(void) {
  uint8_t data = 0U;

  cl_assert_equal_i(prv_queue(&s_a, &s_dev_a), 0);

  /* Waiting completes the queued transfer, which starts the blocking one. */
  s_sync_status = -EIO;
  cl_assert_equal_i(pbl_i2c_write(&s_dev_b, &data, 1U), -EIO);
  cl_assert_equal_i(s_a.done, 1);
  cl_assert_equal_i(s_a.status, -EIO);
}
