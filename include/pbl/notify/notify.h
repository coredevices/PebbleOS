/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>

#include <pbl/kernel/section.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup notify Notify
 * @ingroup subsys
 * @brief State change notifications from the code that owns a state to the code that follows it.
 *
 * A channel holds the latest value of a state, defined by its owner with
 * PBL_NOTIFY_CHANNEL_DEFINE(). Publishing stores a new value and queues every listener of the
 * channel on its work queue. Any number of publishes before a listener runs notify it once, and it
 * reads the latest value. Publishing allocates nothing, cannot fail and may be done from an ISR.
 *
 * Listeners are defined with PBL_NOTIFY_LISTENER_DEFINE() next to the code they drive and
 * collected at link time.
 *
 * @code{.c}
 * // owner
 * PBL_NOTIFY_CHANNEL_DEFINE(foo_state, struct foo_state);
 *
 * pbl_notify_publish(&foo_state, &(struct foo_state){...});
 *
 * // listener
 * static void prv_foo_changed(const struct pbl_notify_channel *chan) {
 *   struct foo_state state;
 *   pbl_notify_read(chan, &state);
 *   ...
 * }
 *
 * PBL_NOTIFY_LISTENER_DEFINE(bar_foo, foo_state, prv_foo_changed, &pbl_sys_workq);
 * @endcode
 * @{
 */

/** @brief Channel. */
struct pbl_notify_channel {
  /** @cond INTERNAL_HIDDEN */
  void *value;
  size_t size;
  /** @endcond */
};

/** @brief Listener function, run on the listener's work queue. */
typedef void (*pbl_notify_cb_t)(const struct pbl_notify_channel *chan);

/** @cond INTERNAL_HIDDEN */
struct pbl_notify__listener {
  struct pbl_work work;
  const struct pbl_notify_channel *chan;
  pbl_notify_cb_t cb;
};

struct pbl_notify__entry {
  struct pbl_notify__listener *listener;
  struct pbl_workq *q;
};

void pbl_notify__run(struct pbl_work *work);
/** @endcond */

/**
 * @brief Declare a channel defined in another file.
 *
 * @param _name Name of the channel.
 */
#define PBL_NOTIFY_CHANNEL_DECLARE(_name) extern struct pbl_notify_channel _name

/**
 * @brief Define a channel, its value zeroed until first published.
 *
 * @param _name Name of the channel.
 * @param _type Type of its value.
 */
#define PBL_NOTIFY_CHANNEL_DEFINE(_name, _type) \
  static _type pbl_notify__value_##_name;       \
  struct pbl_notify_channel _name = {           \
    .value = &pbl_notify__value_##_name,        \
    .size = sizeof(_type),                      \
  }

/**
 * @brief Define a listener of a channel.
 *
 * @param _name Name of the listener, unique in the firmware.
 * @param _chan Channel.
 * @param _cb Function called on changes.
 * @param _q Work queue @p _cb runs on.
 */
#define PBL_NOTIFY_LISTENER_DEFINE(_name, _chan, _cb, _q)                               \
  static struct pbl_notify__listener pbl_notify__listener_##_name = {                   \
    .work = PBL_WORK_INITIALIZER(pbl_notify__run),                                      \
    .chan = &(_chan),                                                                   \
    .cb = (_cb),                                                                        \
  };                                                                                    \
  static const struct pbl_notify__entry pbl_notify__entry_##_name PBL_ITERABLE_SECTION( \
      const struct pbl_notify__entry, notify_lsnrs, #_name) = {                         \
    .listener = &pbl_notify__listener_##_name,                                          \
    .q = (_q),                                                                          \
  }

/**
 * @brief Store a new value and queue the listeners.
 *
 * ISR-safe.
 *
 * @param chan Channel.
 * @param value New value, of the channel's type.
 */
void pbl_notify_publish(struct pbl_notify_channel *chan, const void *value);

/**
 * @brief Read the latest value.
 *
 * ISR-safe.
 *
 * @param chan Channel.
 * @param[out] value Value, of the channel's type.
 */
void pbl_notify_read(const struct pbl_notify_channel *chan, void *value);

/** @} */
