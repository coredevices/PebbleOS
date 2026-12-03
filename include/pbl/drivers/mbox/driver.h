/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/mbox.h>
#include <pbl/kernel/timer.h>

/**
 * @defgroup drivers_mbox_driver Mailbox controller drivers
 * @ingroup drivers_mbox
 * @brief Interface for mailbox controller drivers.
 *
 * A driver embeds a struct pbl_mbox_controller in its instance, sets it up with
 * PBL_MBOX_CONTROLLER_STATE_DEFINE() and PBL_MBOX_CONTROLLER_INIT(), implements the
 * struct pbl_mbox_controller_ops the class calls, and reports received and sent messages with
 * pbl_mbox_chan_received() and pbl_mbox_chan_txdone().
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_mbox_class;
/** @endcond */

/** @brief Channel state, kept by the class. */
struct pbl_mbox_chan_state {
  /** Client, set while the channel is requested. */
  const struct pbl_mbox_client *cl;
  /** Message in flight. */
  const void *tx_msg;
  /** Message queued behind @ref tx_msg. */
  const void *tx_next;
  /** Whether @ref tx_msg is in flight. */
  bool tx_active;
  /** Whether @ref tx_next is queued. */
  bool tx_queued;
  /** Messages sent. */
  uint32_t tx_count;
  /** Messages received. */
  uint32_t rx_count;
};

/** @brief Controller state, kept by the class. */
struct pbl_mbox_controller_state {
  /** Completion poll timer. */
  struct pbl_timer poll;
  /** Controller. */
  const struct pbl_mbox_controller *ctrl;
};

/** @brief Controller operations, implemented by the providers. */
struct pbl_mbox_controller_ops {
  /** Translate a consumer's specifier to a channel index, or return a negative errno. */
  int (*xlate)(const struct pbl_mbox_controller *ctrl, const struct pbl_mbox_chan *chan);
  /** Enable a channel. */
  int (*startup)(const struct pbl_mbox_controller *ctrl, uint8_t idx);
  /** Disable a channel. */
  void (*shutdown)(const struct pbl_mbox_controller *ctrl, uint8_t idx);
  /** Send a message on a channel. */
  int (*send_data)(const struct pbl_mbox_controller *ctrl, uint8_t idx, const void *msg);
  /** Whether the remote took the last message on a channel, for polled completion. */
  bool (*last_tx_done)(const struct pbl_mbox_controller *ctrl, uint8_t idx);
};

/** @brief Mailbox controller. */
struct pbl_mbox_controller {
  /** Device. */
  struct pbl_device dev;
  /** Operations. */
  const struct pbl_mbox_controller_ops *ops;
  /** Controller state. */
  struct pbl_mbox_controller_state *state;
  /** Channel states, @ref num_chans entries. */
  struct pbl_mbox_chan_state *chans;
  /** Number of channels. */
  uint8_t num_chans;
  /** Completion poll period in milliseconds; 0 if the provider reports completion itself. */
  uint16_t txpoll_period_ms;
};

/** @cond INTERNAL_HIDDEN */
void pbl_mbox_poll(struct pbl_timer *timer);
/** @endcond */

/**
 * @brief Define the state of a controller, for providers.
 *
 * @param sym Controller symbol, of type struct pbl_mbox_controller.
 * @param _num_chans Number of channels.
 */
#define PBL_MBOX_CONTROLLER_STATE_DEFINE(sym, _num_chans)           \
  PBL_DEVICE_STATE_DEFINE(sym);                                     \
  extern const struct pbl_mbox_controller sym;                      \
  static struct pbl_mbox_controller_state sym##_mbox_ctrl_state = { \
    .poll = PBL_TIMER_INITIALIZER(pbl_mbox_poll),                   \
    .ctrl = &sym,                                                   \
  };                                                                \
  static struct pbl_mbox_chan_state sym##_mbox_chans[_num_chans]

/**
 * @brief Initializer of a struct pbl_mbox_controller, for providers.
 *
 * @param sym Controller symbol, with its PBL_MBOX_CONTROLLER_STATE_DEFINE().
 * @param _name Device name.
 * @param _init Device init function.
 * @param _parent Parent device, or NULL.
 * @param _ops Operations.
 * @param _txpoll_period_ms Completion poll period in milliseconds, 0 for none.
 */
#define PBL_MBOX_CONTROLLER_INIT(sym, _name, _init, _parent, _ops, _txpoll_period_ms) \
  {                                                                                   \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_mbox_class),        \
    .ops = (_ops),                                                                    \
    .state = &sym##_mbox_ctrl_state,                                                  \
    .chans = sym##_mbox_chans,                                                        \
    .num_chans = sizeof(sym##_mbox_chans) / sizeof(sym##_mbox_chans[0]),              \
    .txpoll_period_ms = (_txpoll_period_ms),                                          \
  }
/**
 * @brief Report a message from the remote, for providers.
 *
 * Called from interrupt context.
 *
 * @param ctrl Controller.
 * @param idx Channel index.
 * @param msg Message, @c nullptr for doorbells.
 */
void pbl_mbox_chan_received(const struct pbl_mbox_controller *ctrl, uint8_t idx, const void *msg);

/**
 * @brief Report that the remote took the last message, for providers with a completion interrupt.
 *
 * Called from interrupt context.
 *
 * @param ctrl Controller.
 * @param idx Channel index.
 * @param ret 0, or a negative errno.
 */
void pbl_mbox_chan_txdone(const struct pbl_mbox_controller *ctrl, uint8_t idx, int ret);

/** @} */
