/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_mbox Mailbox
 * @ingroup drivers
 * @brief Mailbox controller class.
 *
 * A mailbox controller passes messages, or just doorbells, between processors over channels. A
 * consumer holds a struct pbl_mbox_chan, what a devicetree @c mboxes entry describes: the
 * controller and its specifier cells, which the controller translates to one of its channels. It
 * requests the channel with a struct pbl_mbox_client, usually embedded in its own state so the
 * callbacks get back to it with PBL_CONTAINER_OF():
 *
 * @code{.c}
 * static void prv_rx(const struct pbl_mbox_client *cl, const void *msg) {
 *   const struct foo *foo = PBL_CONTAINER_OF(cl, const struct foo, cl);
 *   // interrupt context
 * }
 *
 * ret = pbl_mbox_request(&foo->rx_chan, &foo->cl);
 * ret = pbl_mbox_request(&foo->tx_chan, &foo->cl);
 * ret = pbl_mbox_send(&foo->tx_chan, nullptr);
 * @endcode
 *
 * Doorbell controllers carry no data: messages are @c nullptr and the payload lives in shared
 * memory. One message per channel is in flight; sending while one is in flight queues the new
 * message, replacing an already queued one, and the controller sends it once the first is done.
 * The class reports completed messages through the client's @c tx_done, polling the controller
 * when it has no completion interrupt. A queued message the controller then fails to take is
 * reported there too, with the error.
 * @{
 */

struct pbl_mbox_controller;

/** @brief Maximum number of specifier cells. */
#define PBL_MBOX_MAX_CELLS 2U

/** @brief A channel, as used by a consumer. */
struct pbl_mbox_chan {
  /** Controller. */
  const struct pbl_mbox_controller *ctrl;
  /** Specifier cells, as interpreted by the controller. */
  uint32_t cells[PBL_MBOX_MAX_CELLS];
};

/**
 * @brief Initializer of a struct pbl_mbox_chan.
 *
 * @param _ctrl Controller.
 * @param ... Specifier cells.
 */
#define PBL_MBOX_CHAN(_ctrl, ...)           \
  {                                         \
    .ctrl = (_ctrl), .cells = {__VA_ARGS__} \
  }

/**
 * @brief Check whether a channel reference has a channel.
 *
 * @param chan Channel.
 * @return false for a channel without a controller.
 */
static inline bool pbl_mbox_chan_is_connected(const struct pbl_mbox_chan *chan) {
  return chan->ctrl != nullptr;
}

/** @brief Channel client. */
struct pbl_mbox_client {
  /**
   * Message received, from interrupt context.
   *
   * @param cl Client.
   * @param msg Message, @c nullptr for doorbells.
   */
  void (*rx_callback)(const struct pbl_mbox_client *cl, const void *msg);
  /**
   * Message sent, from interrupt context.
   *
   * @param cl Client.
   * @param msg Message given to pbl_mbox_send().
   * @param ret 0, or a negative errno.
   */
  void (*tx_done)(const struct pbl_mbox_client *cl, const void *msg, int ret);
};

/**
 * @brief Request a channel and enable it.
 *
 * @param chan Channel.
 * @param cl Client, must outlive the request.
 * @return 0 on success, -ENODEV if the controller is not ready, -EINVAL for a bad specifier,
 *         -EBUSY if the channel is already requested, or a negative errno from the provider.
 */
int pbl_mbox_request(const struct pbl_mbox_chan *chan, const struct pbl_mbox_client *cl);

/**
 * @brief Disable a channel and release it, dropping any message in flight.
 *
 * A channel not requested is left alone.
 *
 * @param chan Channel.
 */
void pbl_mbox_free(const struct pbl_mbox_chan *chan);

/**
 * @brief Send a message.
 *
 * Does not wait: the client's @c tx_done reports when the remote took it.
 *
 * @param chan Channel, requested.
 * @param msg Message, @c nullptr for doorbells.
 * @return 0 on success, -EINVAL if the channel is not requested, or a negative errno from the
 *         provider.
 */
int pbl_mbox_send(const struct pbl_mbox_chan *chan, const void *msg);

/** @} */
