/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/kernel/mpu.h>
#include <pbl/kernel/section.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup wire Wire
 * @ingroup subsys
 * @brief Notifications from publishers, the code that owns a state or a stream,
 * to subscribers.
 *
 * The owner defines a channel with PBL_WIRE_CHANNEL_DEFINE() and publishes to
 * it with a datum that fits in a pointer: a small value packed in it, or a
 * token the subscriber passes back to the owner to read more. Subscribers
 * usually read the current state from the owner instead.
 *
 * Subscribers belong to a domain, the context they run in: a work queue, or any
 * other thread or process with a queue of calls. Publishing queues one call to
 * each domain with subscribers of the channel, and that call runs the domain's
 * subscribers in the order they subscribed. Publishing allocates nothing and
 * may be done from an ISR. A domain whose queue is full drops the notification
 * and logs it.
 *
 * Code subscribes at runtime with pbl_wire_subscribe(), in the domain of the
 * caller, or defines subscribers at build time with
 * PBL_WIRE_SUBSCRIBER_DEFINE(). Subscriber nodes are owned by the caller and
 * may live in the memory of an unprivileged process, as subscribing and
 * unsubscribing are syscalls. Unprivileged code may only subscribe to the
 * channels defined with PBL_WIRE_USER_CHANNEL_DEFINE().
 *
 * An owner can be told when a domain gains its first subscriber of its channel
 * or loses its last, e.g. to power a sensor only while someone subscribes, with
 * PBL_WIRE_CHANNEL_DEFINE_TRACKED().
 *
 * @code{.c}
 * // owner
 * PBL_WIRE_CHANNEL_DEFINE(foo_chan);
 *
 * pbl_wire_publish(&foo_chan, (void *)(uintptr_t)level);
 *
 * // subscriber
 * static void prv_foo_changed(void *data, void *context) {
 *   const uint32_t level = (uint32_t)(uintptr_t)data;
 *   ...
 * }
 *
 * static struct pbl_wire_subscriber s_foo_sub = {
 *   .chan = &foo_chan,
 *   .fn = prv_foo_changed,
 * };
 *
 * pbl_wire_subscribe(&s_foo_sub);
 * @endcode
 * @{
 */

struct pbl_wire_domain;

/** @brief Called when a domain gains its first subscriber of a channel or loses
 * its last. */
typedef void (*pbl_wire_changed_fn_t)(const struct pbl_wire_domain *domain, bool subscribed);

/** @brief Channel. */
struct pbl_wire_channel {
  /** @cond INTERNAL_HIDDEN */
  pbl_work_call_fn_t dispatch;
  pbl_wire_changed_fn_t changed;
  struct pbl_workq *changed_q;
  struct pbl_work changed_work;
  uint32_t domains;
  uint32_t reported;
  /** @endcond */
};

/** @brief Subscriber function, run in the subscriber's domain. */
typedef void (*pbl_wire_fn_t)(void *data, void *context);

/** @brief Subscriber, owned by the caller. */
struct pbl_wire_subscriber {
  /** @cond INTERNAL_HIDDEN */
  struct pbl_wire_subscriber *next;
  uint32_t seq;
  /** @endcond */
  /** Channel subscribed to. */
  struct pbl_wire_channel *chan;
  /** Function. */
  pbl_wire_fn_t fn;
  /** Context passed to @ref fn. */
  void *context;
};

/** @brief Domain, the context a set of subscribers runs in. */
struct pbl_wire_domain {
  /** @cond INTERNAL_HIDDEN */
  struct pbl_wire_subscriber *head;
  uint32_t seq;
  uint32_t removals;
  /** @endcond */
};

/** @brief How notifications reach a domain. */
struct pbl_wire_domain_ops {
  /**
   * Queue a call to @p fn in the domain. Called from any context; must not wait
   * in an ISR.
   *
   * @return Whether the call was queued.
   */
  bool (*call)(const void *config, pbl_work_call_fn_t fn, void *data);
  /** Whether the caller runs in the domain. */
  bool (*is_current)(const void *config);
};

/** @brief Configuration of a work queue domain. */
struct pbl_wire_workq_config {
  /** Queue the subscribers run on. */
  struct pbl_workq *q;
  /** Pool the calls take their slots from. */
  struct pbl_work_pool *pool;
};

/** @cond INTERNAL_HIDDEN */
struct pbl_wire__domain_entry {
  struct pbl_wire_domain *domain;
  const struct pbl_wire_domain_ops *ops;
  const void *config;
  bool user;
};

struct pbl_wire__channel_entry {
  struct pbl_wire_channel *chan;
  bool user;
};

struct pbl_wire__static_subscriber {
  struct pbl_wire_channel *chan;
  pbl_wire_fn_t fn;
  void *context;
  struct pbl_wire_domain *domain;
};

extern const struct pbl_wire_domain_ops pbl_wire__workq_ops;

void pbl_wire__dispatch(struct pbl_wire_channel *chan, void *data);
void pbl_wire__changed_run(struct pbl_work *work);

#define PBL_WIRE__DOMAIN_DEFINE(_name, _ops, _config, _user, _attr)                               \
  _attr struct pbl_wire_domain _name;                                                             \
  static const struct pbl_wire__domain_entry pbl_wire__domain_entry_##_name PBL_ITERABLE_SECTION( \
      const struct pbl_wire__domain_entry, wire_domains, #_name) = {                              \
    .domain = &_name,                                                                             \
    .ops = (_ops),                                                                                \
    .config = (_config),                                                                          \
    .user = (_user),                                                                              \
  }
/** @endcond */

/**
 * @brief Define a domain of privileged subscribers.
 *
 * @param _name Name of the domain.
 * @param _ops Operations, see @ref pbl_wire_domain_ops.
 * @param _config Argument of the operations.
 */
#define PBL_WIRE_DOMAIN_DEFINE(_name, _ops, _config) \
  PBL_WIRE__DOMAIN_DEFINE(_name, _ops, _config, false, )

/**
 * @brief Define a domain whose subscribers live in the memory of an
 * unprivileged process.
 *
 * Its list is kept where the process can read but not write it, and the nodes
 * are checked to be the caller's memory whenever a syscall walks them.
 *
 * @param _name Name of the domain.
 * @param _ops Operations, see @ref pbl_wire_domain_ops.
 * @param _config Argument of the operations.
 */
#define PBL_WIRE_USER_DOMAIN_DEFINE(_name, _ops, _config) \
  PBL_WIRE__DOMAIN_DEFINE(_name, _ops, _config, true, PBL_KERNEL_READONLY_DATA)

/**
 * @brief Define a domain served by a work queue.
 *
 * @param _name Name of the domain.
 * @param _q Work queue.
 * @param _pool Pool the calls take their slots from.
 */
#define PBL_WIRE_WORKQ_DOMAIN_DEFINE(_name, _q, _pool)                  \
  static const struct pbl_wire_workq_config pbl_wire__workq_##_name = { \
    .q = (_q),                                                          \
    .pool = (_pool),                                                    \
  };                                                                    \
  PBL_WIRE_DOMAIN_DEFINE(_name, &pbl_wire__workq_ops, &pbl_wire__workq_##_name)

/** @brief Domain of the system work queue. */
extern struct pbl_wire_domain pbl_wire_sys_workq;

/**
 * @brief Declare a channel defined in another file.
 *
 * @param _name Name of the channel.
 */
#define PBL_WIRE_CHANNEL_DECLARE(_name) extern struct pbl_wire_channel _name

/** @cond INTERNAL_HIDDEN */
#define PBL_WIRE__CHANNEL_DEFINE(_name, _changed, _q, _user)                         \
  static void pbl_wire__dispatch_##_name(void *data);                                \
  struct pbl_wire_channel _name = {                                                  \
    .dispatch = pbl_wire__dispatch_##_name,                                          \
    .changed = (_changed),                                                           \
    .changed_q = (_q),                                                               \
    .changed_work = PBL_WORK_INITIALIZER(pbl_wire__changed_run),                     \
  };                                                                                 \
  static const struct pbl_wire__channel_entry pbl_wire__channel_entry_##_name        \
  PBL_ITERABLE_SECTION(const struct pbl_wire__channel_entry, wire_chans, #_name) = { \
    .chan = &_name,                                                                  \
    .user = (_user),                                                                 \
  };                                                                                 \
  static void pbl_wire__dispatch_##_name(void *data) {                               \
    pbl_wire__dispatch(&_name, data);                                                \
  }
/** @endcond */

/**
 * @brief Define a channel whose owner is told when domains subscribe to it or
 * stop.
 *
 * @param _name Name of the channel.
 * @param _changed Function called with the domain and whether it now has
 * subscribers.
 * @param _q Work queue @p _changed runs on. Changes coalesce until it runs.
 */
#define PBL_WIRE_CHANNEL_DEFINE_TRACKED(_name, _changed, _q) \
  PBL_WIRE__CHANNEL_DEFINE(_name, _changed, _q, false)

/**
 * @brief Define a channel.
 *
 * @param _name Name of the channel.
 */
#define PBL_WIRE_CHANNEL_DEFINE(_name) PBL_WIRE__CHANNEL_DEFINE(_name, nullptr, nullptr, false)

/**
 * @brief Define a channel unprivileged code may subscribe to, whose owner is
 * told when domains subscribe to it or stop.
 *
 * @param _name Name of the channel.
 * @param _changed See PBL_WIRE_CHANNEL_DEFINE_TRACKED().
 * @param _q See PBL_WIRE_CHANNEL_DEFINE_TRACKED().
 */
#define PBL_WIRE_USER_CHANNEL_DEFINE_TRACKED(_name, _changed, _q) \
  PBL_WIRE__CHANNEL_DEFINE(_name, _changed, _q, true)

/**
 * @brief Define a channel unprivileged code may subscribe to.
 *
 * @param _name Name of the channel.
 */
#define PBL_WIRE_USER_CHANNEL_DEFINE(_name) PBL_WIRE__CHANNEL_DEFINE(_name, nullptr, nullptr, true)

/**
 * @brief Define a subscriber at build time.
 *
 * It stays subscribed for as long as the system runs and does not count for
 * PBL_WIRE_CHANNEL_DEFINE_TRACKED().
 *
 * @param _name Name of the subscriber, unique in the system.
 * @param _chan Channel.
 * @param _fn Function.
 * @param _context Context passed to @p _fn.
 * @param _domain Domain @p _fn runs in.
 */
#define PBL_WIRE_SUBSCRIBER_DEFINE(_name, _chan, _fn, _context, _domain)                \
  static const struct pbl_wire__static_subscriber pbl_wire__subscriber_##_name          \
  PBL_ITERABLE_SECTION(const struct pbl_wire__static_subscriber, wire_subs, #_name) = { \
    .chan = &(_chan),                                                                   \
    .fn = (_fn),                                                                        \
    .context = (_context),                                                              \
    .domain = &(_domain),                                                               \
  }

/**
 * @brief Subscribe in the domain of the caller.
 *
 * Subscribers run in the order they subscribed. Subscribing again does nothing.
 *
 * @param subscriber Subscriber, valid until unsubscribed.
 */
void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber);

/**
 * @brief Unsubscribe in the domain of the caller.
 *
 * May be called from a subscriber's function, for any subscriber of the
 * domain. Unsubscribing a subscriber that is not subscribed does nothing.
 *
 * @param subscriber Subscriber.
 */
void pbl_wire_unsubscribe(struct pbl_wire_subscriber *subscriber);

/**
 * @brief Publish to the subscribers of a channel.
 *
 * ISR-safe.
 *
 * @param chan Channel.
 * @param data Datum passed to the subscribers.
 */
void pbl_wire_publish(struct pbl_wire_channel *chan, void *data);

/**
 * @brief Publish to the subscribers of a channel, except those of a domain.
 *
 * ISR-safe.
 *
 * @param chan Channel.
 * @param except Domain left out.
 * @param data Datum passed to the subscribers.
 */
void pbl_wire_publish_except(struct pbl_wire_channel *chan, const struct pbl_wire_domain *except,
                             void *data);

/**
 * @brief Drop all the subscribers of a domain, e.g. once the process it serves
 * has exited.
 *
 * @param domain Domain.
 */
void pbl_wire_domain_clear(struct pbl_wire_domain *domain);

/** @} */
