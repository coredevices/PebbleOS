/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stddef.h>
#include <stdint.h>

#include <pbl/kernel/assert.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>
#include <pbl/wire/wire.h>

PBL_LOG_MODULE_DEFINE(wire, CONFIG_WIRE_LOG_LEVEL);

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_wire__domain_entry, wire_domains);
PBL_ITERABLE_SECTION_DECLARE(const struct pbl_wire__channel_entry, wire_chans);
PBL_ITERABLE_SECTION_DECLARE(const struct pbl_wire__static_subscriber, wire_subs);

static bool prv_workq_call(const void *config, pbl_work_call_fn_t fn, void *data) {
  const struct pbl_wire_workq_config *c = config;
  return pbl_work_call(c->q, c->pool, fn, data, PBL_NO_WAIT) == 0;
}

static bool prv_workq_is_current(const void *config) {
  const struct pbl_wire_workq_config *c = config;
  return pbl_workq_is_current(c->q);
}

const struct pbl_wire_domain_ops pbl_wire__workq_ops = {
  .call = prv_workq_call,
  .is_current = prv_workq_is_current,
};

static bool prv_sys_workq_call(const void *config, pbl_work_call_fn_t fn, void *data) {
  return pbl_sys_work_try_call(fn, data);
}

static bool prv_sys_workq_is_current(const void *config) {
  return pbl_workq_is_current(&pbl_sys_workq);
}

static const struct pbl_wire_domain_ops s_sys_workq_ops = {
  .call = prv_sys_workq_call,
  .is_current = prv_sys_workq_is_current,
};

PBL_WIRE_DOMAIN_DEFINE(pbl_wire_sys_workq, &s_sys_workq_ops, nullptr);

static uint32_t prv_bit(const struct pbl_wire__domain_entry *e) {
  const ptrdiff_t index = e - PBL_ITERABLE_SECTION_START(wire_domains);
  PBL_ASSERTN(index >= 0 && index < 32);
  return 1U << index;
}

static const struct pbl_wire__domain_entry *prv_entry(const struct pbl_wire_domain *domain) {
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_wire__domain_entry, wire_domains, e) {
    if (e->domain == domain) {
      return e;
    }
  }
  return nullptr;
}

static const struct pbl_wire__domain_entry *prv_current(void) {
  // Unprivileged code cannot read the state of the other domains
  const bool user = pbl_is_user_context();
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_wire__domain_entry, wire_domains, e) {
    if ((!user || e->user) && e->ops->is_current(e->config)) {
      return e;
    }
  }
  return nullptr;
}

static const struct pbl_wire__channel_entry *prv_channel(const struct pbl_wire_channel *chan) {
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_wire__channel_entry, wire_chans, e) {
    if (e->chan == chan) {
      return e;
    }
  }
  return nullptr;
}

//! Fails the syscall of an unprivileged caller unless it may subscribe to a channel.
static void prv_verify_channel(const struct pbl_wire_channel *chan, bool from_user) {
  if (!from_user) {
    return;
  }
  const struct pbl_wire__channel_entry *c = prv_channel(chan);
  if ((c == nullptr) || !c->user) {
    pbl_syscall_fail();
  }
}

//! Checks a node before a syscall reads it, as an unprivileged process can link anything.
//! @p count bounds the walk, so a list made circular ends it.
static void prv_verify(const struct pbl_wire_subscriber *sub, bool from_user, uint32_t *count) {
  if (!from_user) {
    return;
  }
  if (++*count > CONFIG_WIRE_USER_SUBSCRIBERS_MAX) {
    pbl_syscall_fail();
  }
  pbl_syscall_verify_user(sub, sizeof(*sub));
}

#define PRV_DOMAIN_SET(_e, _field, _val)                          \
  do {                                                            \
    if ((_e)->user) {                                             \
      PBL_KERNEL_READONLY_DATA_SET((_e)->domain->_field, (_val)); \
    } else {                                                      \
      (_e)->domain->_field = (_val);                              \
    }                                                             \
  } while (0)

static bool prv_subscribes(const struct pbl_wire__domain_entry *e,
                           const struct pbl_wire_channel *chan, bool from_user) {
  uint32_t count = 0;
  for (const struct pbl_wire_subscriber *sub = e->domain->head; sub != nullptr; sub = sub->next) {
    prv_verify(sub, from_user, &count);
    if (sub->chan == chan) {
      return true;
    }
  }
  return false;
}

//! Sets whether a domain has subscribers of a channel, and tells the owner if
//! that changed.
static void prv_set(struct pbl_wire_channel *chan, uint32_t bit, bool on) {
  pbl_irq_lock();
  const bool was_on = (chan->domains & bit) != 0;
  if (on) {
    chan->domains |= bit;
  } else {
    chan->domains &= ~bit;
  }
  pbl_irq_unlock();

  if ((was_on != on) && (chan->changed != nullptr)) {
    pbl_work_submit(chan->changed_q, &chan->changed_work);
  }
}

void pbl_wire__changed_run(struct pbl_work *work) {
  struct pbl_wire_channel *chan = PBL_CONTAINER_OF(work, struct pbl_wire_channel, changed_work);

  pbl_irq_lock();
  const uint32_t domains = chan->domains;
  const uint32_t diff = domains ^ chan->reported;
  chan->reported = domains;
  pbl_irq_unlock();

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_wire__domain_entry, wire_domains, e) {
    const uint32_t bit = prv_bit(e);
    if (diff & bit) {
      chan->changed(e->domain, (domains & bit) != 0);
    }
  }
}

PBL_SYSCALL(void, pbl_wire_subscribe, (VAL, struct pbl_wire_subscriber *, subscriber)) {
  const struct pbl_wire__domain_entry *e = prv_current();
  PBL_ASSERTN(e != nullptr);
  if (from_user) {
    if (!e->user) {
      pbl_syscall_fail();
    }
    pbl_syscall_verify_user(subscriber, sizeof(*subscriber));
  }
  struct pbl_wire_channel *chan = subscriber->chan;
  prv_verify_channel(chan, from_user);

  // Appended, so subscribers run in the order they subscribed
  struct pbl_wire_subscriber *tail = nullptr;
  bool first = true;
  uint32_t count = 0;
  for (struct pbl_wire_subscriber *sub = e->domain->head; sub != nullptr; sub = sub->next) {
    prv_verify(sub, from_user, &count);
    if (sub == subscriber) {
      return;
    }
    if (sub->chan == chan) {
      first = false;
    }
    tail = sub;
  }

  uint32_t seq = e->domain->seq;
  if (seq == UINT32_MAX) {
    seq = 0;
    for (struct pbl_wire_subscriber *sub = e->domain->head; sub != nullptr; sub = sub->next) {
      sub->seq = ++seq;
    }
  }
  subscriber->seq = ++seq;
  PRV_DOMAIN_SET(e, seq, seq);

  subscriber->next = nullptr;
  if (tail != nullptr) {
    tail->next = subscriber;
  } else {
    PRV_DOMAIN_SET(e, head, subscriber);
  }
  if (first) {
    prv_set(chan, prv_bit(e), true);
  }
}

PBL_SYSCALL(void, pbl_wire_unsubscribe, (VAL, struct pbl_wire_subscriber *, subscriber)) {
  const struct pbl_wire__domain_entry *e = prv_current();
  PBL_ASSERTN(e != nullptr);
  if (from_user && !e->user) {
    pbl_syscall_fail();
  }

  struct pbl_wire_subscriber *prev = nullptr;
  uint32_t count = 0;
  for (struct pbl_wire_subscriber *sub = e->domain->head; sub != nullptr;
       prev = sub, sub = sub->next) {
    prv_verify(sub, from_user, &count);
    if (sub != subscriber) {
      continue;
    }
    // The process may have changed it since it subscribed
    struct pbl_wire_channel *chan = sub->chan;
    prv_verify_channel(chan, from_user);

    if (prev != nullptr) {
      prev->next = sub->next;
    } else {
      PRV_DOMAIN_SET(e, head, sub->next);
    }
    PRV_DOMAIN_SET(e, removals, e->domain->removals + 1U);
    if (!prv_subscribes(e, chan, from_user)) {
      prv_set(chan, prv_bit(e), false);
    }
    return;
  }
}

void pbl_wire__dispatch(struct pbl_wire_channel *chan, void *data) {
  const struct pbl_wire__domain_entry *e = prv_current();
  if (e == nullptr) {
    return;
  }

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_wire__static_subscriber, wire_subs, s) {
    if ((s->chan == chan) && (s->domain == e->domain)) {
      s->fn(data, s->context);
    }
  }

  const struct pbl_wire_domain *domain = e->domain;
  // Subscribers added by a function wait for the next notification
  const uint32_t end = domain->seq;
  const struct pbl_wire_subscriber *sub = domain->head;
  while ((sub != nullptr) && (sub->seq <= end)) {
    if (sub->chan != chan) {
      sub = sub->next;
      continue;
    }

    const uint32_t seq = sub->seq;
    const uint32_t removals = domain->removals;
    sub->fn(data, sub->context);
    if (domain->removals == removals) {
      sub = sub->next;
      continue;
    }

    // The function unsubscribed nodes, maybe this one or the next: go on from the list
    sub = domain->head;
    while ((sub != nullptr) && (sub->seq <= seq)) {
      sub = sub->next;
    }
  }
}

void pbl_wire_publish_except(struct pbl_wire_channel *chan, const struct pbl_wire_domain *except,
                             void *data) {
  uint32_t domains = chan->domains;
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_wire__static_subscriber, wire_subs, s) {
    if (s->chan == chan) {
      domains |= prv_bit(prv_entry(s->domain));
    }
  }

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_wire__domain_entry, wire_domains, e) {
    if ((e->domain != except) && (domains & prv_bit(e)) &&
        !e->ops->call(e->config, chan->dispatch, data)) {
      PBL_LOG_WRN("Dropped a notification for domain %p", e->domain);
    }
  }
}

void pbl_wire_publish(struct pbl_wire_channel *chan, void *data) {
  pbl_wire_publish_except(chan, nullptr, data);
}

void pbl_wire_domain_clear(struct pbl_wire_domain *domain) {
  const struct pbl_wire__domain_entry *e = prv_entry(domain);
  PBL_ASSERTN(e != nullptr);

  PRV_DOMAIN_SET(e, head, nullptr);
  PRV_DOMAIN_SET(e, removals, domain->removals + 1U);
  const uint32_t bit = prv_bit(e);
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_wire__channel_entry, wire_chans, c) {
    prv_set(c->chan, bit, false);
  }
}
