/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

// Wire run synchronously: publishing calls every subscriber at once, whatever
// its domain.

#include <pbl/wire/wire.h>

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_wire__static_subscriber, wire_subs);

struct pbl_wire_domain pbl_wire_sys_workq;

static struct pbl_wire_subscriber *s_subscribers;

const struct pbl_wire_domain_ops pbl_wire__workq_ops;

void pbl_wire__dispatch(struct pbl_wire_channel *chan, void *data) {
}

void pbl_wire__changed_run(struct pbl_work *work) {
}

void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber) {
  struct pbl_wire_subscriber **p = &s_subscribers;
  for (; *p != nullptr; p = &(*p)->next) {
    if (*p == subscriber) {
      return;
    }
  }
  subscriber->next = nullptr;
  *p = subscriber;
}

void pbl_wire_unsubscribe(struct pbl_wire_subscriber *subscriber) {
  for (struct pbl_wire_subscriber **p = &s_subscribers; *p != nullptr; p = &(*p)->next) {
    if (*p == subscriber) {
      *p = subscriber->next;
      return;
    }
  }
}

void pbl_wire_publish_except(struct pbl_wire_channel *chan, const struct pbl_wire_domain *except,
                             void *data) {
  pbl_wire_publish(chan, data);
}

void pbl_wire_publish(struct pbl_wire_channel *chan, void *data) {
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_wire__static_subscriber, wire_subs, s) {
    if (s->chan == chan) {
      s->fn(data, s->context);
    }
  }
  struct pbl_wire_subscriber *l = s_subscribers;
  while (l != nullptr) {
    struct pbl_wire_subscriber *next = l->next;
    if (l->chan == chan) {
      l->fn(data, l->context);
    }
    l = next;
  }
}

void pbl_wire_domain_clear(struct pbl_wire_domain *domain) {
  s_subscribers = nullptr;
}
