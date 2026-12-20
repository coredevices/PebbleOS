/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_dma DMA
 * @ingroup drivers
 * @brief DMA controller class.
 *
 * A reduced Linux dmaengine for peripheral (slave) transfers. A DMA controller is a struct
 * pbl_dma_controller device with numbered channels. A consumer holds a struct pbl_dma_chan, what
 * a devicetree @c dmas entry describes: controller, channel, request line of the peripheral and
 * controller-specific configuration such as the priority. It sets the peripheral side of the
 * channel up once, then starts one transfer at a time on a memory buffer:
 *
 * @code{.c}
 * static const struct pbl_dma_chan s_rx =
 *     PBL_DMA_CHAN(&dt_dmac1, 5, SF32LB52_DMA_REQ_I2C2, SF32LB_DMA_PL_HIGH);
 *
 * const struct pbl_dma_slave_config cfg = {
 *   .src_addr = fifo_addr,
 *   .src_addr_width = PBL_DMA_SLAVE_BUSWIDTH_1_BYTE,
 * };
 *
 * ret = pbl_dma_slave_config(&s_rx, &cfg);
 *
 * ret = pbl_dma_prep_slave_single(&s_rx, buf, len, PBL_DMA_DEV_TO_MEM, nullptr, nullptr);
 * ...
 * ret = pbl_dma_terminate(&s_rx);
 * @endcode
 *
 * Unlike dmaengine there is no descriptor queue: preparing a transfer starts it, and a channel
 * runs one transfer at a time. A cyclic transfer runs over a ring of periods until terminated,
 * calling its callback at the end of each period. The memory side uses the peripheral's bus width,
 * so lengths are a multiple of it. Buffers must be reachable by the controller; cache maintenance
 * is up to the consumer. Calls may be made from interrupt context; a channel belongs to one
 * consumer.
 * @{
 */

struct pbl_dma_controller;

/** @brief Transfer direction. */
enum pbl_dma_dir {
  /** Memory to the peripheral. */
  PBL_DMA_MEM_TO_DEV,
  /** Peripheral to memory. */
  PBL_DMA_DEV_TO_MEM,
};

/** @brief Peripheral register width, in bytes. */
enum pbl_dma_slave_buswidth {
  /** 1 byte. */
  PBL_DMA_SLAVE_BUSWIDTH_1_BYTE = 1,
  /** 2 bytes. */
  PBL_DMA_SLAVE_BUSWIDTH_2_BYTES = 2,
  /** 4 bytes. */
  PBL_DMA_SLAVE_BUSWIDTH_4_BYTES = 4,
};

/**
 * @brief Memory a bus master reaches at another address than the CPU, from the dma-ranges of its
 * bus.
 */
struct pbl_dma_window {
  /** Start, as the CPU sees it. */
  uintptr_t cpu;
  /** Start, as the bus master sees it. */
  uintptr_t dma;
  /** Size, 0 for none. */
  size_t size;
};

/** @brief Initializer of a struct pbl_dma_window. */
#define PBL_DMA_WINDOW(_cpu, _dma, _size) {.cpu = (_cpu), .dma = (_dma), .size = (_size)}

/**
 * @brief Address a bus master uses for a CPU address.
 *
 * @param window Window of the bus master.
 * @param addr Address, as the CPU sees it.
 * @return The address in the window, or @p addr outside it.
 */
static inline uintptr_t pbl_dma_window_addr(const struct pbl_dma_window *window, uintptr_t addr) {
  if (addr - window->cpu < window->size) {
    return addr - window->cpu + window->dma;
  }

  return addr;
}

/** @brief Peripheral side of a channel. */
struct pbl_dma_slave_config {
  /** Peripheral register read from, for @ref PBL_DMA_DEV_TO_MEM transfers. */
  uintptr_t src_addr;
  /** Peripheral register written to, for @ref PBL_DMA_MEM_TO_DEV transfers. */
  uintptr_t dst_addr;
  /** Width of @ref src_addr. */
  enum pbl_dma_slave_buswidth src_addr_width;
  /** Width of @ref dst_addr. */
  enum pbl_dma_slave_buswidth dst_addr_width;
  /**
   * Most reads of @ref src_addr per request of the peripheral, as many as it has ready when it
   * requests. 0 and 1 are one.
   */
  uint32_t src_maxburst;
  /** Most writes of @ref dst_addr per request of the peripheral. 0 and 1 are one. */
  uint32_t dst_maxburst;
};

/**
 * @brief Transfer end callback, called from interrupt context.
 *
 * @param arg Callback argument.
 * @param status 0 when the transfer completed, or a negative errno.
 */
typedef void (*pbl_dma_callback_t)(void *arg, int status);

/** @brief A channel, as used by a consumer. */
struct pbl_dma_chan {
  /** Controller. */
  const struct pbl_dma_controller *ctrl;
  /** Channel number, from 0, unless the controller binds requests to channels itself. */
  uint8_t channel;
  /** Request line of the peripheral, from the controller's header. */
  uint8_t request;
  /** Controller-specific configuration, from the controller's header. */
  uint32_t config;
};

/**
 * @brief Initializer for a struct pbl_dma_chan.
 *
 * @param _ctrl Controller.
 * @param _channel Channel number, from 0.
 * @param _request Request line of the peripheral.
 * @param _config Controller-specific configuration.
 */
#define PBL_DMA_CHAN(_ctrl, _channel, _request, _config) \
  {.ctrl = (_ctrl), .channel = (_channel), .request = (_request), .config = (_config)}

/**
 * @brief Set the peripheral side of a stopped channel up.
 *
 * @param chan Channel.
 * @param cfg Peripheral side.
 * @return 0, @c -EINVAL for a configuration the controller cannot do, or another negative errno.
 */
int pbl_dma_slave_config(const struct pbl_dma_chan *chan, const struct pbl_dma_slave_config *cfg);

/**
 * @brief Start a transfer between a buffer and the peripheral.
 *
 * @param chan Channel, set up with pbl_dma_slave_config().
 * @param buf Buffer.
 * @param len Length in bytes, a multiple of the peripheral's bus width.
 * @param dir Direction.
 * @param callback Called when the transfer ends, or NULL.
 * @param arg Callback argument.
 * @return 0, @c -EBUSY if a transfer is running, @c -EINVAL for a transfer the controller cannot
 * do, or another negative errno.
 */
int pbl_dma_prep_slave_single(const struct pbl_dma_chan *chan, void *buf, size_t len,
                              enum pbl_dma_dir dir, pbl_dma_callback_t callback, void *arg);

/**
 * @brief Start a cyclic transfer between a ring of periods and the peripheral.
 *
 * The transfer wraps around at the end of the ring and runs until pbl_dma_terminate().
 * @p callback is called with status 0 at the end of each period, and with a negative errno once
 * if the transfer fails, which stops the channel.
 *
 * @param chan Channel, set up with pbl_dma_slave_config().
 * @param buf Ring.
 * @param buf_len Length of the ring in bytes, a multiple of @p period_len.
 * @param period_len Length of a period in bytes, a multiple of the peripheral's bus width.
 * @param dir Direction.
 * @param callback Called at the end of each period.
 * @param arg Callback argument.
 * @return 0, @c -EBUSY if a transfer is running, @c -ENOTSUP if the controller has no cyclic
 * transfers, @c -EINVAL for a ring the controller cannot run, or another negative errno.
 */
int pbl_dma_prep_dma_cyclic(const struct pbl_dma_chan *chan, void *buf, size_t buf_len,
                            size_t period_len, enum pbl_dma_dir dir, pbl_dma_callback_t callback,
                            void *arg);

/**
 * @brief Stop a channel. No callback is called for the transfer it stops.
 *
 * @param chan Channel.
 * @return 0 or a negative errno.
 */
int pbl_dma_terminate(const struct pbl_dma_chan *chan);

/**
 * @brief Read the bytes left of a channel's transfer.
 *
 * @param chan Channel.
 * @param[out] residue Bytes not transferred yet.
 * @return 0 or a negative errno.
 */
int pbl_dma_tx_status(const struct pbl_dma_chan *chan, size_t *residue);

/** @} */
