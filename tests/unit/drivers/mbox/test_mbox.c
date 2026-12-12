/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/mbox/driver.h>

#include <pbl_test.h>

#define NUM_CHANS 2

/* Kernel timer: started and fired by hand. */
static struct pbl_timer *s_timer;
static int s_timer_starts;

void pbl_timer_start(struct pbl_timer *timer, pbl_timeout_t delay) {
  s_timer = timer;
  s_timer_starts++;
}

bool pbl_timer_is_active(const struct pbl_timer *timer) {
  return s_timer == timer;
}

static void prv_timer_fire(void) {
  struct pbl_timer *timer = s_timer;

  pbl_test_assert(timer != nullptr);
  s_timer = nullptr;
  timer->fn(timer);
}

static int s_irq_depth;

void pbl_irq_lock(void) {
  s_irq_depth++;
}

void pbl_irq_unlock(void) {
  pbl_test_assert(s_irq_depth > 0);
  s_irq_depth--;
}

/* Fake controller: cell 0 is the channel index. */
static int s_startup_ret;
static int s_startups;
static int s_shutdowns;
static int s_send_ret;
static int s_sends;
static const void *s_sent;
static bool s_hw_done[NUM_CHANS];

static int prv_xlate(const struct pbl_mbox_controller *ctrl, const struct pbl_mbox_chan *chan) {
  return (int)chan->cells[0];
}

static int prv_startup(const struct pbl_mbox_controller *ctrl, uint8_t idx) {
  s_startups++;
  return s_startup_ret;
}

static void prv_shutdown(const struct pbl_mbox_controller *ctrl, uint8_t idx) {
  s_shutdowns++;
}

static int prv_send_data(const struct pbl_mbox_controller *ctrl, uint8_t idx, const void *msg) {
  pbl_test_assert(s_irq_depth > 0);
  s_sends++;
  s_sent = msg;
  return s_send_ret;
}

static bool prv_last_tx_done(const struct pbl_mbox_controller *ctrl, uint8_t idx) {
  return s_hw_done[idx];
}

static const struct pbl_mbox_controller_ops s_ops = {
  .xlate = prv_xlate,
  .startup = prv_startup,
  .shutdown = prv_shutdown,
  .send_data = prv_send_data,
  .last_tx_done = prv_last_tx_done,
};

PBL_MBOX_CONTROLLER_STATE_DEFINE(s_ctrl, NUM_CHANS);
const struct pbl_mbox_controller s_ctrl =
    PBL_MBOX_CONTROLLER_INIT(s_ctrl, "mbox", nullptr, nullptr, &s_ops, 1);

PBL_MBOX_CONTROLLER_STATE_DEFINE(s_irq_ctrl, 1);
const struct pbl_mbox_controller s_irq_ctrl =
    PBL_MBOX_CONTROLLER_INIT(s_irq_ctrl, "mbox-irq", nullptr, nullptr, &s_ops, 0);

static const struct pbl_mbox_chan s_chan0 = PBL_MBOX_CHAN(&s_ctrl, 0);
static const struct pbl_mbox_chan s_chan1 = PBL_MBOX_CHAN(&s_ctrl, 1);
static const struct pbl_mbox_chan s_chan_bad = PBL_MBOX_CHAN(&s_ctrl, NUM_CHANS);
static const struct pbl_mbox_chan s_chan_err = PBL_MBOX_CHAN(&s_ctrl, (uint32_t)-ENOENT);
static const struct pbl_mbox_chan s_irq_chan = PBL_MBOX_CHAN(&s_irq_ctrl, 0);

/* Client */
static int s_rx;
static const void *s_rx_msg;
static int s_tx_done;
static const void *s_tx_done_msg;
static int s_tx_done_ret;

static void prv_rx(const struct pbl_mbox_client *cl, const void *msg) {
  s_rx++;
  s_rx_msg = msg;
}

static void prv_tx_done(const struct pbl_mbox_client *cl, const void *msg, int ret) {
  pbl_test_assert_eq(s_irq_depth, 0);
  s_tx_done++;
  s_tx_done_msg = msg;
  s_tx_done_ret = ret;
}

static const struct pbl_mbox_client s_cl = {.rx_callback = prv_rx, .tx_done = prv_tx_done};
static const struct pbl_mbox_client s_quiet_cl = {0};

static const int s_msg_a = 1;
static const int s_msg_b = 2;

PBL_TEST_SETUP(mbox) {
  s_ctrl_device_state = (struct pbl_device_state){0};
  s_irq_ctrl_device_state = (struct pbl_device_state){0};
  for (int i = 0; i < NUM_CHANS; i++) {
    s_ctrl_mbox_chans[i] = (struct pbl_mbox_chan_state){0};
    s_hw_done[i] = false;
  }
  s_irq_ctrl_mbox_chans[0] = (struct pbl_mbox_chan_state){0};
  s_timer = nullptr;
  s_timer_starts = 0;
  s_irq_depth = 0;
  s_startup_ret = 0;
  s_startups = 0;
  s_shutdowns = 0;
  s_send_ret = 0;
  s_sends = 0;
  s_sent = nullptr;
  s_rx = 0;
  s_rx_msg = nullptr;
  s_tx_done = 0;
  s_tx_done_msg = nullptr;
  s_tx_done_ret = 1;
}

PBL_TEST_TEARDOWN(mbox) {
  pbl_test_assert_eq(s_irq_depth, 0);
}

static void prv_up(void) {
  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
  pbl_test_assert_eq(pbl_mbox_request(&s_chan0, &s_cl), 0);
}

PBL_TEST(mbox, request) {
  prv_up();
  pbl_test_assert_eq(s_startups, 1);
  pbl_test_assert_ptr_eq(s_ctrl_mbox_chans[0].cl, &s_cl);
}

PBL_TEST(mbox, request_not_ready) {
  pbl_test_assert_eq(pbl_mbox_request(&s_chan0, &s_cl), -ENODEV);
  pbl_test_assert_eq(s_startups, 0);
}

PBL_TEST(mbox, request_bad_specifier) {
  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
  pbl_test_assert_eq(pbl_mbox_request(&s_chan_bad, &s_cl), -EINVAL);
  pbl_test_assert_eq(pbl_mbox_request(&s_chan_err, &s_cl), -ENOENT);
  pbl_test_assert_eq(s_startups, 0);
}

PBL_TEST(mbox, request_busy) {
  prv_up();
  pbl_test_assert_eq(pbl_mbox_request(&s_chan0, &s_quiet_cl), -EBUSY);
  pbl_test_assert_ptr_eq(s_ctrl_mbox_chans[0].cl, &s_cl);
  pbl_test_assert_eq(s_startups, 1);
}

PBL_TEST(mbox, request_startup_failure) {
  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
  s_startup_ret = -EIO;
  pbl_test_assert_eq(pbl_mbox_request(&s_chan1, &s_cl), -EIO);
  pbl_test_assert_ptr_eq(s_ctrl_mbox_chans[1].cl, nullptr);

  s_startup_ret = 0;
  pbl_test_assert_eq(pbl_mbox_request(&s_chan1, &s_cl), 0);
}

PBL_TEST(mbox, free) {
  prv_up();
  pbl_test_assert_eq(pbl_mbox_send(&s_chan0, &s_msg_a), 0);
  pbl_test_assert_eq(pbl_mbox_send(&s_chan0, &s_msg_b), 0);

  pbl_mbox_free(&s_chan0);
  pbl_test_assert_eq(s_shutdowns, 1);
  pbl_test_assert_ptr_eq(s_ctrl_mbox_chans[0].cl, nullptr);

  /* A completion after the free is dropped */
  pbl_mbox_chan_txdone(&s_ctrl, 0, 0);
  pbl_test_assert_eq(s_tx_done, 0);
  pbl_test_assert_eq(s_sends, 1);

  pbl_test_assert_eq(pbl_mbox_send(&s_chan0, &s_msg_a), -EINVAL);
  pbl_test_assert_eq(pbl_mbox_request(&s_chan0, &s_quiet_cl), 0);
}

PBL_TEST(mbox, free_bad_specifier) {
  pbl_mbox_free(&s_chan_bad);
  pbl_mbox_free(&s_chan_err);
  pbl_test_assert_eq(s_shutdowns, 0);
}

PBL_TEST(mbox, send_needs_client) {
  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
  pbl_test_assert_eq(pbl_mbox_send(&s_chan1, &s_msg_a), -EINVAL);
  pbl_test_assert_eq(pbl_mbox_send(&s_chan_bad, &s_msg_a), -EINVAL);
  pbl_test_assert_eq(pbl_mbox_send(&s_chan_err, &s_msg_a), -ENOENT);
  pbl_test_assert_eq(s_sends, 0);
}

PBL_TEST(mbox, send_and_irq_completion) {
  prv_up();
  pbl_test_assert_eq(pbl_mbox_send(&s_chan0, &s_msg_a), 0);
  pbl_test_assert_eq(s_sends, 1);
  pbl_test_assert_ptr_eq(s_sent, &s_msg_a);
  pbl_test_assert_eq(s_ctrl_mbox_chans[0].tx_count, 1);

  pbl_mbox_chan_txdone(&s_ctrl, 0, -EIO);
  pbl_test_assert_eq(s_tx_done, 1);
  pbl_test_assert_ptr_eq(s_tx_done_msg, &s_msg_a);
  pbl_test_assert_eq(s_tx_done_ret, -EIO);

  /* Only one completion per message */
  pbl_mbox_chan_txdone(&s_ctrl, 0, 0);
  pbl_test_assert_eq(s_tx_done, 1);
}

PBL_TEST(mbox, send_queues_while_busy) {
  prv_up();
  pbl_test_assert_eq(pbl_mbox_send(&s_chan0, &s_msg_a), 0);
  pbl_test_assert_eq(pbl_mbox_send(&s_chan0, &s_msg_b), 0);
  pbl_test_assert_eq(s_sends, 1);

  pbl_mbox_chan_txdone(&s_ctrl, 0, 0);
  pbl_test_assert_eq(s_tx_done, 1);
  pbl_test_assert_ptr_eq(s_tx_done_msg, &s_msg_a);
  pbl_test_assert_eq(s_sends, 2);
  pbl_test_assert_ptr_eq(s_sent, &s_msg_b);

  pbl_mbox_chan_txdone(&s_ctrl, 0, 0);
  pbl_test_assert_eq(s_tx_done, 2);
  pbl_test_assert_ptr_eq(s_tx_done_msg, &s_msg_b);
  pbl_test_assert_eq(s_ctrl_mbox_chans[0].tx_count, 2);
}

PBL_TEST(mbox, queued_send_failure) {
  prv_up();
  pbl_test_assert_eq(pbl_mbox_send(&s_chan0, &s_msg_a), 0);
  pbl_test_assert_eq(pbl_mbox_send(&s_chan0, &s_msg_b), 0);

  s_send_ret = -EIO;
  pbl_mbox_chan_txdone(&s_ctrl, 0, 0);
  pbl_test_assert_eq(s_sends, 2);
  pbl_test_assert_eq(s_tx_done, 2);
  pbl_test_assert_ptr_eq(s_tx_done_msg, &s_msg_b);
  pbl_test_assert_eq(s_tx_done_ret, -EIO);

  /* Nothing is in flight */
  pbl_mbox_chan_txdone(&s_ctrl, 0, 0);
  pbl_test_assert_eq(s_tx_done, 2);
  s_send_ret = 0;
  pbl_test_assert_eq(pbl_mbox_send(&s_chan0, &s_msg_a), 0);
  pbl_test_assert_eq(s_sends, 3);
}

PBL_TEST(mbox, free_unrequested) {
  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
  pbl_mbox_free(&s_chan1);
  pbl_test_assert_eq(s_shutdowns, 0);
}

PBL_TEST(mbox, send_error) {
  prv_up();
  s_send_ret = -EIO;
  pbl_test_assert_eq(pbl_mbox_send(&s_chan0, &s_msg_a), -EIO);
  pbl_test_assert(!s_ctrl_mbox_chans[0].tx_active);
  pbl_test_assert_eq(s_ctrl_mbox_chans[0].tx_count, 0);
  pbl_test_assert_ptr_eq(s_timer, nullptr);
}

PBL_TEST(mbox, polled_completion) {
  prv_up();
  pbl_test_assert_eq(pbl_mbox_request(&s_chan1, &s_cl), 0);
  pbl_test_assert_eq(pbl_mbox_send(&s_chan0, &s_msg_a), 0);
  pbl_test_assert_eq(pbl_mbox_send(&s_chan1, &s_msg_b), 0);
  pbl_test_assert_eq(s_timer_starts, 1);

  /* Nothing done yet: polls again */
  prv_timer_fire();
  pbl_test_assert_eq(s_tx_done, 0);
  pbl_test_assert_eq(s_timer_starts, 2);

  /* One done, the other still pending */
  s_hw_done[1] = true;
  prv_timer_fire();
  pbl_test_assert_eq(s_tx_done, 1);
  pbl_test_assert_ptr_eq(s_tx_done_msg, &s_msg_b);
  pbl_test_assert_eq(s_tx_done_ret, 0);
  pbl_test_assert_eq(s_timer_starts, 3);

  s_hw_done[0] = true;
  prv_timer_fire();
  pbl_test_assert_eq(s_tx_done, 2);
  pbl_test_assert_ptr_eq(s_timer, nullptr);
  pbl_test_assert_eq(s_timer_starts, 3);
}

PBL_TEST(mbox, irq_controller_does_not_poll) {
  pbl_test_assert_eq(pbl_device_init(&s_irq_ctrl.dev), 0);
  pbl_test_assert_eq(pbl_mbox_request(&s_irq_chan, &s_quiet_cl), 0);
  pbl_test_assert_eq(pbl_mbox_send(&s_irq_chan, &s_msg_a), 0);
  pbl_test_assert_eq(s_timer_starts, 0);

  /* A client without callbacks */
  pbl_mbox_chan_txdone(&s_irq_ctrl, 0, 0);
  pbl_test_assert(!s_irq_ctrl_mbox_chans[0].tx_active);
  pbl_mbox_chan_received(&s_irq_ctrl, 0, &s_msg_b);
  pbl_test_assert_eq(s_irq_ctrl_mbox_chans[0].rx_count, 1);
}

PBL_TEST(mbox, receive) {
  prv_up();
  pbl_mbox_chan_received(&s_ctrl, 0, &s_msg_b);
  pbl_test_assert_eq(s_rx, 1);
  pbl_test_assert_ptr_eq(s_rx_msg, &s_msg_b);
  pbl_test_assert_eq(s_ctrl_mbox_chans[0].rx_count, 1);

  pbl_mbox_chan_received(&s_ctrl, 0, nullptr);
  pbl_test_assert_eq(s_rx, 2);
  pbl_test_assert_ptr_eq(s_rx_msg, nullptr);
}

PBL_TEST(mbox, receive_without_client_counts) {
  pbl_test_assert_eq(pbl_device_init(&s_ctrl.dev), 0);
  pbl_mbox_chan_received(&s_ctrl, 1, &s_msg_a);
  pbl_test_assert_eq(s_ctrl_mbox_chans[1].rx_count, 1);
  pbl_test_assert_eq(s_rx, 0);
}

PBL_TEST(mbox, out_of_range_events_ignored) {
  prv_up();
  pbl_mbox_chan_received(&s_ctrl, NUM_CHANS, &s_msg_a);
  pbl_mbox_chan_txdone(&s_ctrl, NUM_CHANS, 0);
  pbl_test_assert_eq(s_rx + s_tx_done, 0);
}
