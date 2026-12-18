/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "kernel.h"

#include <pbl/kernel/poll.h>
#include <pbl/kernel/work.h>

void pbl_poll_group_init(struct pbl_poll_group *g) {
  *g = (struct pbl_poll_group)PBL_POLL_GROUP_INITIALIZER;
}

void pbl_poll_group_add(struct pbl_poll_group *g, struct pbl_msgq *q) {
  PBL_ASSERTN(q->group == nullptr);
  unsigned int key = arch_irq_lock();
  q->group = g;
  // Keep members in the order they were added.
  struct pbl_msgq **link = &g->members;
  while (*link != nullptr) {
    link = &(*link)->group_next;
  }
  *link = q;
  g->capacity += q->max_msgs;
  arch_irq_unlock(key);
}

// Scans the members starting after the one returned last time so a busy
// queue cannot starve the others.
static struct pbl_msgq *prv_ready_member(struct pbl_poll_group *g) {
  struct pbl_msgq *cursor = g->backend.cursor;
  for (struct pbl_msgq *m = cursor ? cursor->group_next : g->members; m != nullptr;
       m = m->group_next) {
    if (m->backend.count > 0U) {
      g->backend.cursor = m;
      return m;
    }
  }
  for (struct pbl_msgq *m = g->members; m != nullptr; m = m->group_next) {
    if (m->backend.count > 0U) {
      g->backend.cursor = m;
      return m;
    }
    if (m == cursor) {
      break;
    }
  }
  return nullptr;
}

struct pbl_msgq *pbl_poll_group_wait(struct pbl_poll_group *g, pbl_timeout_t timeout) {
  PBL_ASSERTN(!arch_in_isr() && g->members != nullptr);
  struct pbl_msgq *ready;
  unsigned int key = arch_irq_lock();
  while ((ready = prv_ready_member(g)) == nullptr) {
    if (pbl_timeout_is_no_wait(timeout) || sched_block(&g->backend.waitq, timeout, key) != 0) {
      break;
    }
  }
  arch_irq_unlock(key);
  return ready;
}

void pbl_poll_group_set_work(struct pbl_poll_group *g, struct pbl_workq *q, struct pbl_work *work) {
  unsigned int key = arch_irq_lock();
  g->workq = q;
  g->work = work;
  const bool pending = !pbl_poll_group_is_empty(g);
  arch_irq_unlock(key);

  if (pending) {
    (void)pbl_work_submit(q, work);
  }
}

bool pbl_poll_group_is_empty(const struct pbl_poll_group *g) {
  for (const struct pbl_msgq *m = g->members; m != nullptr; m = m->group_next) {
    if (m->backend.count > 0U) {
      return false;
    }
  }
  return true;
}
