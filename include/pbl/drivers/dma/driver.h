/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/dma.h>

/**
 * @defgroup drivers_dma_driver DMA controller drivers
 * @ingroup drivers_dma
 * @brief Interface for DMA controller drivers.
 *
 * A driver embeds a struct pbl_dma_controller in its instance, sets it up with
 * PBL_DMA_CONTROLLER_STATE_DEFINE() and PBL_DMA_CONTROLLER_INIT(), implements the
 * struct pbl_dma_controller_ops the class calls, and reports transfer ends with
 * pbl_dma_complete().
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_dma_class;
/** @endcond */

/** @brief DMA controller driver operations. */
struct pbl_dma_controller_ops {
  /**
   * Optional, for controllers that bind requests to channels of their own, as a request router:
   * the channel the request of @p chan is bound to, which the class keeps the state of and the
   * other operations get, or @c -EINVAL for a request not bound. Without it, the channel of
   * @p chan.
   */
  int (*channel)(const struct pbl_dma_controller *ctrl, const struct pbl_dma_chan *chan);
  /**
   * Set the peripheral side of a stopped channel up, binding the request to a channel when the
   * controller does. Returns 0 or a negative errno.
   */
  int (*slave_config)(const struct pbl_dma_controller *ctrl, const struct pbl_dma_chan *chan,
                      const struct pbl_dma_slave_config *cfg);
  /** Start a transfer on a configured channel. Returns 0 or a negative errno. */
  int (*prep_slave_single)(const struct pbl_dma_controller *ctrl, uint8_t channel, void *buf,
                           size_t len, enum pbl_dma_dir dir);
  /**
   * Optional. Start a cyclic transfer on a configured channel, reporting each period with
   * pbl_dma_complete(). Returns 0, @c -EINVAL for a ring the controller cannot run, or a negative
   * errno.
   */
  int (*prep_dma_cyclic)(const struct pbl_dma_controller *ctrl, uint8_t channel, void *buf,
                         size_t buf_len, size_t period_len, enum pbl_dma_dir dir);
  /** Stop a channel. Returns 0 or a negative errno. */
  int (*terminate)(const struct pbl_dma_controller *ctrl, uint8_t channel);
  /** Read the bytes left of a channel's transfer. Returns 0 or a negative errno. */
  int (*tx_status)(const struct pbl_dma_controller *ctrl, uint8_t channel, size_t *residue);
};

/** @brief Runtime state of a channel. */
struct pbl_dma_chan_state {
  /** Peripheral side, from pbl_dma_slave_config(). */
  struct pbl_dma_slave_config cfg;
  /** Transfer end callback, or NULL. */
  pbl_dma_callback_t callback;
  /** Callback argument. */
  void *arg;
};

/** @brief A DMA controller. */
struct pbl_dma_controller {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_dma_controller_ops *ops;
  /** State of each channel. */
  struct pbl_dma_chan_state *chans;
  /** Number of channels. */
  uint8_t num_channels;
};

/**
 * @brief Define the class state of DMA controller @p sym, for the driver's define macro.
 *
 * @param sym Symbol of the controller instance.
 * @param _num_channels Number of channels.
 */
#define PBL_DMA_CONTROLLER_STATE_DEFINE(sym, _num_channels) \
  PBL_DEVICE_STATE_DEFINE(sym);                             \
  static struct pbl_dma_chan_state sym##_dma_chans[_num_channels]

/**
 * @brief Initializer for the struct pbl_dma_controller of controller @p sym.
 *
 * @param sym Symbol of the controller instance, with its state defined by
 * PBL_DMA_CONTROLLER_STATE_DEFINE().
 * @param _name Name.
 * @param _init Device init function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_DMA_CONTROLLER_INIT(sym, _name, _init, _parent, _ops)             \
  {                                                                           \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_dma_class), \
    .ops = (_ops),                                                            \
    .chans = sym##_dma_chans,                                                 \
    .num_channels = sizeof(sym##_dma_chans) / sizeof(sym##_dma_chans[0]),     \
  }

/**
 * @brief Report the end of a channel's transfer, or of a period of a cyclic one, calling its
 * callback.
 *
 * Called by controller drivers from their interrupt handlers.
 *
 * @param ctrl Controller.
 * @param channel Channel.
 * @param status 0 when the transfer completed, or a negative errno.
 */
void pbl_dma_complete(const struct pbl_dma_controller *ctrl, uint8_t channel, int status);

/** @} */
