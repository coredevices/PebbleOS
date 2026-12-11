/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/assert.h>
#include <pbl/kernel/irq.h>
#include <pbl/notify/notify.h>
#include <pbl/util/misc.h>

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_notify__entry, notify_lsnrs);

void pbl_notify__run(struct pbl_work *work) {
  struct pbl_notify_listener *l = PBL_CONTAINER_OF(work, struct pbl_notify_listener, work);

  l->cb(l->chan, l->user_data);
}

static void prv_notify(struct pbl_notify_listener *l) {
  if (l->q != nullptr) {
    pbl_work_submit(l->q, &l->work);
  } else {
    l->cb(l->chan, l->user_data);
  }
}

void pbl_notify_publish(struct pbl_notify_channel *chan, const void *value) {
  pbl_irq_lock();
  if (chan->size > 0) {
    memcpy(chan->value, value, chan->size);
  }
  chan->seq++;
  for (struct pbl_notify_listener *l = chan->listeners; l != nullptr; l = l->next) {
    pbl_work_submit(l->q, &l->work);
  }
  pbl_irq_unlock();

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_notify__entry, notify_lsnrs, e) {
    if (e->listener->chan == chan) {
      prv_notify(e->listener);
    }
  }
}

uint32_t pbl_notify_read(const struct pbl_notify_channel *chan, void *value) {
  pbl_irq_lock();
  if (chan->size > 0) {
    memcpy(value, chan->value, chan->size);
  }
  const uint32_t seq = chan->seq;
  pbl_irq_unlock();

  return seq;
}

void pbl_notify_listener_add(struct pbl_notify_channel *chan, struct pbl_notify_listener *listener,
                             pbl_notify_cb_t cb, void *user_data, struct pbl_workq *q) {
  PBL_ASSERTN(q != nullptr);

  *listener = (struct pbl_notify_listener){
    .chan = chan,
    .cb = cb,
    .user_data = user_data,
    .q = q,
  };
  pbl_work_init(&listener->work, pbl_notify__run);

  pbl_irq_lock();
  listener->next = chan->listeners;
  chan->listeners = listener;
  pbl_irq_unlock();
}

void pbl_notify_listener_remove(struct pbl_notify_listener *listener) {
  struct pbl_notify_channel *chan = listener->chan;

  pbl_irq_lock();
  for (struct pbl_notify_listener **p = &chan->listeners; *p != nullptr; p = &(*p)->next) {
    if (*p == listener) {
      *p = listener->next;
      break;
    }
  }
  pbl_irq_unlock();

  pbl_work_cancel_sync(&listener->work);
}
