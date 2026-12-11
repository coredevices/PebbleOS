/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/irq.h>
#include <pbl/notify/notify.h>
#include <pbl/util/misc.h>

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_notify__entry, notify_lsnrs);

void pbl_notify__run(struct pbl_work *work) {
  struct pbl_notify__listener *l = PBL_CONTAINER_OF(work, struct pbl_notify__listener, work);

  l->cb(l->chan);
}

void pbl_notify_publish(struct pbl_notify_channel *chan, const void *value) {
  pbl_irq_lock();
  memcpy(chan->value, value, chan->size);
  pbl_irq_unlock();

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_notify__entry, notify_lsnrs, e) {
    if (e->listener->chan == chan) {
      pbl_work_submit(e->q, &e->listener->work);
    }
  }
}

void pbl_notify_read(const struct pbl_notify_channel *chan, void *value) {
  pbl_irq_lock();
  memcpy(value, chan->value, chan->size);
  pbl_irq_unlock();
}
