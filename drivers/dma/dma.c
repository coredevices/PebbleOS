/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/dma/driver.h>
#include <pbl/kernel/irq.h>

PBL_DEVICE_CLASS_DEFINE(pbl_dma_class, "dma");

// The channel of the controller, or a negative errno
static int prv_channel(const struct pbl_dma_chan *chan) {
  const struct pbl_dma_controller *ctrl = chan->ctrl;
  int channel;

  if (!pbl_device_is_ready(&ctrl->dev)) {
    return -ENODEV;
  }

  channel = (ctrl->ops->channel != nullptr) ? ctrl->ops->channel(ctrl, chan) : chan->channel;
  if (channel < 0) {
    return channel;
  }
  if (channel >= ctrl->num_channels) {
    return -EINVAL;
  }

  return channel;
}

// No DMA reaches the RAM only the CPU does
static bool prv_reachable(const void *buf, size_t len) {
#if CONFIG_LOCAL_RAM_SIZE
  uintptr_t start = (uintptr_t)buf;

  return start + len <= CONFIG_LOCAL_RAM_BASE ||
         start >= CONFIG_LOCAL_RAM_BASE + CONFIG_LOCAL_RAM_SIZE;
#else
  (void)buf;
  (void)len;

  return true;
#endif
}

static bool prv_valid_width(enum pbl_dma_slave_buswidth width) {
  return width == PBL_DMA_SLAVE_BUSWIDTH_1_BYTE || width == PBL_DMA_SLAVE_BUSWIDTH_2_BYTES ||
         width == PBL_DMA_SLAVE_BUSWIDTH_4_BYTES;
}

int pbl_dma_slave_config(const struct pbl_dma_chan *chan, const struct pbl_dma_slave_config *cfg) {
  int ret;

  if (!pbl_device_is_ready(&chan->ctrl->dev)) {
    return -ENODEV;
  }

  // Before the driver sets a channel up that it does not have
  if (chan->ctrl->ops->channel == nullptr && chan->channel >= chan->ctrl->num_channels) {
    return -EINVAL;
  }

  if ((cfg->src_addr != 0U && !prv_valid_width(cfg->src_addr_width)) ||
      (cfg->dst_addr != 0U && !prv_valid_width(cfg->dst_addr_width))) {
    return -EINVAL;
  }

  ret = chan->ctrl->ops->slave_config(chan->ctrl, chan, cfg);
  if (ret != 0) {
    return ret;
  }

  ret = prv_channel(chan);
  if (ret < 0) {
    return ret;
  }

  chan->ctrl->chans[ret].cfg = *cfg;

  return 0;
}

static int prv_check_dir(const struct pbl_dma_chan_state *state, enum pbl_dma_dir dir) {
  if ((dir == PBL_DMA_DEV_TO_MEM && state->cfg.src_addr == 0U) ||
      (dir == PBL_DMA_MEM_TO_DEV && state->cfg.dst_addr == 0U)) {
    return -EINVAL;
  }

  return 0;
}

int pbl_dma_prep_slave_single(const struct pbl_dma_chan *chan, void *buf, size_t len,
                              enum pbl_dma_dir dir, pbl_dma_callback_t callback, void *arg) {
  struct pbl_dma_chan_state *state;
  pbl_dma_callback_t old_callback;
  void *old_arg;
  int channel = prv_channel(chan);
  int ret;

  if (channel < 0) {
    return channel;
  }

  state = &chan->ctrl->chans[channel];
  if (prv_check_dir(state, dir) != 0 || len == 0U || !prv_reachable(buf, len)) {
    return -EINVAL;
  }

  // The interrupt of a transfer still running must not get the callback of this one
  pbl_irq_lock();
  old_callback = state->callback;
  old_arg = state->arg;
  state->callback = callback;
  state->arg = arg;
  ret = chan->ctrl->ops->prep_slave_single(chan->ctrl, (uint8_t)channel, buf, len, dir);
  if (ret != 0) {
    state->callback = old_callback;
    state->arg = old_arg;
  }
  pbl_irq_unlock();

  return ret;
}

int pbl_dma_prep_dma_cyclic(const struct pbl_dma_chan *chan, void *buf, size_t buf_len,
                            size_t period_len, enum pbl_dma_dir dir, pbl_dma_callback_t callback,
                            void *arg) {
  struct pbl_dma_chan_state *state;
  pbl_dma_callback_t old_callback;
  void *old_arg;
  int channel = prv_channel(chan);
  int ret;

  if (channel < 0) {
    return channel;
  }

  if (chan->ctrl->ops->prep_dma_cyclic == nullptr) {
    return -ENOTSUP;
  }

  state = &chan->ctrl->chans[channel];
  if (prv_check_dir(state, dir) != 0 || period_len == 0U || buf_len < period_len ||
      (buf_len % period_len) != 0U || !prv_reachable(buf, buf_len)) {
    return -EINVAL;
  }

  pbl_irq_lock();
  old_callback = state->callback;
  old_arg = state->arg;
  state->callback = callback;
  state->arg = arg;
  ret =
      chan->ctrl->ops->prep_dma_cyclic(chan->ctrl, (uint8_t)channel, buf, buf_len, period_len, dir);
  if (ret != 0) {
    state->callback = old_callback;
    state->arg = old_arg;
  }
  pbl_irq_unlock();

  return ret;
}

int pbl_dma_terminate(const struct pbl_dma_chan *chan) {
  int channel = prv_channel(chan);

  if (channel < 0) {
    return channel;
  }

  return chan->ctrl->ops->terminate(chan->ctrl, (uint8_t)channel);
}

int pbl_dma_tx_status(const struct pbl_dma_chan *chan, size_t *residue) {
  int channel = prv_channel(chan);

  if (channel < 0) {
    return channel;
  }

  return chan->ctrl->ops->tx_status(chan->ctrl, (uint8_t)channel, residue);
}

void pbl_dma_complete(const struct pbl_dma_controller *ctrl, uint8_t channel, int status) {
  const struct pbl_dma_chan_state *state = &ctrl->chans[channel];

  if (state->callback != nullptr) {
    state->callback(state->arg, status);
  }
}
