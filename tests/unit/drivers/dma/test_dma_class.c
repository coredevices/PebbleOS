/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/dma/driver.h>

#include <pbl_test.h>

#define NUM_CHANNELS 4U
#define NUM_REQUESTS 8U

static int s_configs;
static int s_last_channel;
// Channel each request of the router is bound to, or -1
static int s_bound[NUM_REQUESTS];
static int s_calls;
static int s_status;
static int s_prep_ret;

void pbl_irq_lock(void) {
}

void pbl_irq_unlock(void) {
}

static int prv_init(const struct pbl_device *dev) {
  return 0;
}

static int prv_slave_config(const struct pbl_dma_controller *ctrl, const struct pbl_dma_chan *chan,
                            const struct pbl_dma_slave_config *cfg) {
  s_configs++;
  return 0;
}

static int prv_prep(const struct pbl_dma_controller *ctrl, uint8_t channel, void *buf, size_t len,
                    enum pbl_dma_dir dir) {
  s_last_channel = channel;
  return s_prep_ret;
}

static int prv_terminate(const struct pbl_dma_controller *ctrl, uint8_t channel) {
  s_last_channel = channel;
  return 0;
}

static int prv_tx_status(const struct pbl_dma_controller *ctrl, uint8_t channel, size_t *residue) {
  s_last_channel = channel;
  *residue = 0U;
  return 0;
}

static int prv_router_slave_config(const struct pbl_dma_controller *ctrl,
                                   const struct pbl_dma_chan *chan,
                                   const struct pbl_dma_slave_config *cfg) {
  if (chan->request >= NUM_REQUESTS) {
    return -EINVAL;
  }

  s_configs++;
  s_bound[chan->request] = (int)(chan->request % NUM_CHANNELS);
  return 0;
}

static int prv_router_channel(const struct pbl_dma_controller *ctrl,
                              const struct pbl_dma_chan *chan) {
  if (chan->request >= NUM_REQUESTS || s_bound[chan->request] < 0) {
    return -EINVAL;
  }

  return s_bound[chan->request];
}

static const struct pbl_dma_controller_ops s_ops = {
  .slave_config = prv_slave_config,
  .prep_slave_single = prv_prep,
  .terminate = prv_terminate,
  .tx_status = prv_tx_status,
};

static const struct pbl_dma_controller_ops s_router_ops = {
  .channel = prv_router_channel,
  .slave_config = prv_router_slave_config,
  .prep_slave_single = prv_prep,
  .terminate = prv_terminate,
  .tx_status = prv_tx_status,
};

PBL_DMA_CONTROLLER_STATE_DEFINE(s_dma, NUM_CHANNELS);
static const struct pbl_dma_controller s_dma =
    PBL_DMA_CONTROLLER_INIT(s_dma, "dma", prv_init, nullptr, &s_ops);

PBL_DMA_CONTROLLER_STATE_DEFINE(s_router, NUM_CHANNELS);
static const struct pbl_dma_controller s_router =
    PBL_DMA_CONTROLLER_INIT(s_router, "router", prv_init, nullptr, &s_router_ops);

static const struct pbl_dma_slave_config s_rx = {
  .src_addr = 0x40000000U,
  .src_addr_width = PBL_DMA_SLAVE_BUSWIDTH_1_BYTE,
};

static void prv_callback(void *arg, int status) {
  (*(int *)arg)++;
  s_status = status;
}

PBL_TEST_SETUP(dma_class) {
  s_configs = 0;
  s_last_channel = -1;
  s_calls = 0;
  s_status = 1;
  s_prep_ret = 0;
  for (uint32_t i = 0U; i < NUM_REQUESTS; i++) {
    s_bound[i] = -1;
  }
  pbl_test_assert_eq(pbl_device_init(&s_dma.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_router.dev), 0);
}

PBL_TEST(dma_class, channel_out_of_range_never_reaches_the_driver) {
  const struct pbl_dma_chan chan = PBL_DMA_CHAN(&s_dma, NUM_CHANNELS, 0U, 0U);
  uint8_t buf[4];
  size_t residue;

  pbl_test_assert_eq(pbl_dma_slave_config(&chan, &s_rx), -EINVAL);
  pbl_test_assert_eq(s_configs, 0);
  pbl_test_assert_eq(
      pbl_dma_prep_slave_single(&chan, buf, sizeof(buf), PBL_DMA_DEV_TO_MEM, nullptr, nullptr),
      -EINVAL);
  pbl_test_assert_eq(pbl_dma_terminate(&chan), -EINVAL);
  pbl_test_assert_eq(pbl_dma_tx_status(&chan, &residue), -EINVAL);
  pbl_test_assert_eq(s_last_channel, -1);
}

PBL_TEST(dma_class, channel_is_the_one_of_the_consumer) {
  const struct pbl_dma_chan chan = PBL_DMA_CHAN(&s_dma, 2U, 0U, 0U);
  uint8_t buf[4];
  int calls = 0;

  pbl_test_assert_eq(pbl_dma_slave_config(&chan, &s_rx), 0);
  pbl_test_assert_eq(
      pbl_dma_prep_slave_single(&chan, buf, sizeof(buf), PBL_DMA_DEV_TO_MEM, prv_callback, &calls),
      0);
  pbl_test_assert_eq(s_last_channel, 2);

  pbl_dma_complete(&s_dma, 2U, 0);
  pbl_test_assert_eq(calls, 1);
  pbl_test_assert_eq(s_status, 0);
}

PBL_TEST(dma_class, router_keeps_state_of_the_bound_channel) {
  // Request 6 binds to channel 2, beyond the channel number the consumer gives
  const struct pbl_dma_chan chan = PBL_DMA_CHAN(&s_router, 0U, 6U, 0U);
  uint8_t buf[4];
  int calls = 0;

  pbl_test_assert_eq(pbl_dma_slave_config(&chan, &s_rx), 0);
  pbl_test_assert_eq(
      pbl_dma_prep_slave_single(&chan, buf, sizeof(buf), PBL_DMA_DEV_TO_MEM, prv_callback, &calls),
      0);
  pbl_test_assert_eq(s_last_channel, 2);
  pbl_test_assert_eq(pbl_dma_terminate(&chan), 0);
  pbl_test_assert_eq(s_last_channel, 2);

  pbl_dma_complete(&s_router, 2U, -EIO);
  pbl_test_assert_eq(calls, 1);
  pbl_test_assert_eq(s_status, -EIO);
}

PBL_TEST(dma_class, router_request_is_checked_by_the_driver) {
  const struct pbl_dma_chan chan = PBL_DMA_CHAN(&s_router, 0U, NUM_REQUESTS, 0U);

  pbl_test_assert_eq(pbl_dma_slave_config(&chan, &s_rx), -EINVAL);
  pbl_test_assert_eq(s_configs, 0);
}

PBL_TEST(dma_class, router_request_not_bound_is_refused) {
  const struct pbl_dma_chan chan = PBL_DMA_CHAN(&s_router, 0U, 5U, 0U);
  uint8_t buf[4];

  pbl_test_assert_eq(
      pbl_dma_prep_slave_single(&chan, buf, sizeof(buf), PBL_DMA_DEV_TO_MEM, nullptr, nullptr),
      -EINVAL);
  pbl_test_assert_eq(s_last_channel, -1);
}

PBL_TEST(dma_class, busy_channel_keeps_the_callback_of_its_transfer) {
  const struct pbl_dma_chan chan = PBL_DMA_CHAN(&s_dma, 1U, 0U, 0U);
  uint8_t buf[4];
  int calls = 0;
  int other_calls = 0;

  pbl_test_assert_eq(pbl_dma_slave_config(&chan, &s_rx), 0);
  pbl_test_assert_eq(
      pbl_dma_prep_slave_single(&chan, buf, sizeof(buf), PBL_DMA_DEV_TO_MEM, prv_callback, &calls),
      0);

  s_prep_ret = -EBUSY;
  pbl_test_assert_eq(pbl_dma_prep_slave_single(&chan, buf, sizeof(buf), PBL_DMA_DEV_TO_MEM,
                                               prv_callback, &other_calls),
                     -EBUSY);

  pbl_dma_complete(&s_dma, 1U, 0);
  pbl_test_assert_eq(calls, 1);
  pbl_test_assert_eq(other_calls, 0);
}
