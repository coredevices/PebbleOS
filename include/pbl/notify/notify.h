/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/kernel/section.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup notify Notify
 * @ingroup subsys
 * @brief State change notifications from the code that owns a state to the code that follows it.
 *
 * A channel holds the latest value of a state, defined by its owner with
 * PBL_NOTIFY_CHANNEL_DEFINE(). Publishing stores a new value and notifies every listener of the
 * channel. A listener either runs in the context of the publisher, or on a work queue: then any
 * number of publishes before it runs notify it once, and it reads the latest value. Publishing
 * allocates nothing and cannot fail.
 *
 * Listeners are defined with PBL_NOTIFY_LISTENER_DEFINE() next to the code they drive and
 * collected at link time, or added at runtime with pbl_notify_listener_add().
 *
 * @code{.c}
 * // owner
 * PBL_NOTIFY_CHANNEL_DEFINE(foo_state, struct foo_state);
 *
 * struct foo_state state = {...};
 * pbl_notify_publish(&foo_state, &state);
 *
 * // listener
 * static void prv_foo_changed(struct pbl_notify_channel *chan, void *user_data) {
 *   struct foo_state state;
 *   pbl_notify_read(chan, &state);
 *   ...
 * }
 *
 * PBL_NOTIFY_LISTENER_DEFINE(bar_foo, foo_state, prv_foo_changed, nullptr, &pbl_sys_workq);
 * @endcode
 * @{
 */

struct pbl_notify_channel;

/**
 * @brief Listener function.
 *
 * @param chan Channel that changed.
 * @param user_data Data of the listener.
 */
typedef void (*pbl_notify_cb_t)(struct pbl_notify_channel *chan, void *user_data);

/** @brief Listener of a channel. */
struct pbl_notify_listener {
  /** @cond INTERNAL_HIDDEN */
  struct pbl_work work;
  struct pbl_notify_listener *next;
  struct pbl_notify_channel *chan;
  pbl_notify_cb_t cb;
  void *user_data;
  struct pbl_workq *q;
  /** @endcond */
};

/** @brief Channel. */
struct pbl_notify_channel {
  /** @cond INTERNAL_HIDDEN */
  void *value;
  size_t size;
  uint32_t seq;
  struct pbl_notify_listener *listeners;
  /** @endcond */
};

/** @cond INTERNAL_HIDDEN */
struct pbl_notify__entry {
  struct pbl_notify_listener *listener;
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
 * @brief Define a channel without a value, for events that carry no state.
 *
 * @param _name Name of the channel.
 */
#define PBL_NOTIFY_SIGNAL_DEFINE(_name) struct pbl_notify_channel _name = {}

/**
 * @brief Define a listener of a channel.
 *
 * @param _name Name of the listener, unique in the firmware.
 * @param _chan Channel.
 * @param _cb Function called on changes.
 * @param _user_data Data passed to @p _cb.
 * @param _q Work queue @p _cb runs on, or nullptr to run it in the context of the publisher,
 * which may be an ISR.
 */
#define PBL_NOTIFY_LISTENER_DEFINE(_name, _chan, _cb, _user_data, _q)                   \
  static struct pbl_notify_listener pbl_notify__listener_##_name = {                    \
    .work = PBL_WORK_INITIALIZER(pbl_notify__run),                                      \
    .chan = &(_chan),                                                                   \
    .cb = (_cb),                                                                        \
    .user_data = (_user_data),                                                          \
    .q = (_q),                                                                          \
  };                                                                                    \
  static const struct pbl_notify__entry pbl_notify__entry_##_name PBL_ITERABLE_SECTION( \
      const struct pbl_notify__entry, notify_lsnrs, #_name) = {                         \
    .listener = &pbl_notify__listener_##_name,                                          \
  }

/**
 * @brief Store a new value and notify the listeners.
 *
 * ISR-safe. Listeners without a work queue run before this returns.
 *
 * @param chan Channel.
 * @param value New value, of the channel's type; ignored for signals.
 */
void pbl_notify_publish(struct pbl_notify_channel *chan, const void *value);

/**
 * @brief Read the latest value.
 *
 * ISR-safe.
 *
 * @param chan Channel.
 * @param[out] value Value, of the channel's type.
 * @return Number of publishes so far, which wraps around.
 */
uint32_t pbl_notify_read(const struct pbl_notify_channel *chan, void *value);

/**
 * @brief Add a listener at runtime. Thread context only.
 *
 * @param chan Channel.
 * @param[out] listener Listener, which must stay valid until removed.
 * @param cb Function called on changes.
 * @param user_data Data passed to @p cb.
 * @param q Work queue @p cb runs on.
 */
void pbl_notify_listener_add(struct pbl_notify_channel *chan, struct pbl_notify_listener *listener,
                             pbl_notify_cb_t cb, void *user_data, struct pbl_workq *q);

/**
 * @brief Remove a listener added with pbl_notify_listener_add(). Thread context only.
 *
 * On return the listener is not running, unless called by the listener itself, and will not run
 * again.
 *
 * @param listener Listener.
 */
void pbl_notify_listener_remove(struct pbl_notify_listener *listener);

/** @} */
