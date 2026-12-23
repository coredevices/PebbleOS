/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "canopen_internal.h"

#include <errno.h>
#include <inttypes.h>
#include <string.h>

#include <pbl/kernel/thread.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>

PBL_LOG_MODULE_DEFINE(canopen, CONFIG_CANOPEN_LOG_LEVEL);

PBL_WORKQ_DEFINE(pbl_canopen__workq);
static struct pbl_thread s_thread;
PBL_THREAD_STACK_DEFINE(s_stack, CONFIG_CANOPEN_THREAD_STACK_SIZE);
static PBL_MUTEX_DEFINE(s_thread_lock);
static bool s_thread_started;

/* NMT */

void pbl_canopen__set_nmt(struct pbl_canopen *co, enum pbl_canopen_nmt_state state) {
  const struct pbl_canopen_callbacks *cb = co->cfg.cb;
  enum pbl_canopen_nmt_state old = co->nmt;

  if (old == state) {
    return;
  }

  PBL_LOG_DBG("NMT state %02x", state);
  co->nmt = state;
  if (state != PBL_CANOPEN_NMT_PRE_OPERATIONAL && state != PBL_CANOPEN_NMT_OPERATIONAL) {
    pbl_canopen__sdo_reset(co);
  }
  co->tp->nmt(co, old);
#ifdef CONFIG_CANOPEN_CIA402
  pbl_canopen__cia402_nmt(co, old);
#endif

  if (cb != nullptr && cb->nmt != nullptr) {
    cb->nmt(co, state, co->cfg.arg);
  }
}

void pbl_canopen__reset(struct pbl_canopen *co, enum pbl_canopen_reset reset) {
  const struct pbl_canopen_callbacks *cb = co->cfg.cb;

  co->nmt = PBL_CANOPEN_NMT_INITIALIZING;
  pbl_canopen__sdo_reset(co);
  co->tp->reset_begin(co);

  pbl_canopen__od_reset(co, reset == PBL_CANOPEN_RESET_NODE);
#ifdef CONFIG_CANOPEN_STORAGE
  pbl_canopen__storage_load(co, reset == PBL_CANOPEN_RESET_NODE);
#endif
  pbl_canopen__emcy_reset(co);
#ifdef CONFIG_CANOPEN_CIA402
  pbl_canopen__cia402_reset(co);
#endif
  if (cb != nullptr && cb->reset != nullptr) {
    cb->reset(co, reset, co->cfg.arg);
  }

  co->tp->reset_end(co);
}

/* API */

static void prv_thread_start(void) {
  (void)pbl_mutex_lock(&s_thread_lock, PBL_FOREVER);
  if (!s_thread_started) {
    const struct pbl_thread_attr attr = {
      .name = "CANopen",
      .entry = pbl_workq_thread,
      .arg = &pbl_canopen__workq,
      .prio = CONFIG_CANOPEN_THREAD_PRIO,
      .privileged = true,
      .stack = s_stack,
      .stack_size = sizeof(s_stack),
    };

    pbl_canopen__workq.thread = &s_thread;
    (void)pbl_thread_create(&s_thread, &attr);
    s_thread_started = true;
  }
  pbl_mutex_unlock(&s_thread_lock);
}

int pbl_canopen_init(struct pbl_canopen *co, const struct pbl_canopen_config *cfg) {
  const struct pbl_canopen_od *od = cfg->od;
  const struct pbl_canopen__transport *tp = nullptr;

  if (od == nullptr || cfg->node_id > 127U) {
    return -EINVAL;
  }
  if (cfg->can != nullptr && cfg->esc != nullptr) {
    return -EINVAL;
  }
#ifdef CONFIG_CANOPEN_CAN
  if (cfg->can != nullptr) {
    if (cfg->node_id == 0U || cfg->bitrate == 0U) {
      return -EINVAL;
    }
    tp = &pbl_canopen__can;
  }
#endif
#ifdef CONFIG_CANOPEN_ETHERCAT
  if (cfg->esc != nullptr) {
    if (od->ethercat == nullptr) {
      return -EINVAL;
    }
    tp = &pbl_canopen__ethercat;
  }
#endif
  if (tp == nullptr) {
    return -EINVAL;
  }
#ifndef CONFIG_CANOPEN_STORAGE
  if (pbl_canopen__od_find(od, PBL_CANOPEN__IDX_STORE, 1U) != nullptr) {
    return -ENOTSUP;
  }
#endif

  memset(co, 0, sizeof(*co));
  pbl_mutex_init(&co->lock);
  co->cfg = *cfg;
  co->tp = tp;
  co->nmt = PBL_CANOPEN_NMT_INITIALIZING;
  pbl_canopen__sdo_init(co);
#ifdef CONFIG_CANOPEN_CAN
  if (tp == &pbl_canopen__can) {
    pbl_canopen__can_init(co);
  }
#endif
#ifdef CONFIG_CANOPEN_ETHERCAT
  if (tp == &pbl_canopen__ethercat) {
    int ret = pbl_canopen__ethercat_init(co);

    if (ret != 0) {
      return ret;
    }
  }
#endif

  prv_thread_start();

  return 0;
}

int pbl_canopen_start(struct pbl_canopen *co) {
  int ret;

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  if (co->started) {
    pbl_mutex_unlock(&co->lock);
    return -EALREADY;
  }

  ret = co->tp->start(co);
  if (ret != 0) {
    pbl_mutex_unlock(&co->lock);
    return ret;
  }

  co->started = true;
  pbl_canopen__reset(co, PBL_CANOPEN_RESET_NODE);
  pbl_mutex_unlock(&co->lock);

  PBL_LOG_DBG("node %u started", co->cfg.node_id);

  return 0;
}

int pbl_canopen_stop(struct pbl_canopen *co) {
  int ret;

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  if (!co->started) {
    pbl_mutex_unlock(&co->lock);
    return 0;
  }
  co->started = false;
  co->nmt = PBL_CANOPEN_NMT_INITIALIZING;
  pbl_mutex_unlock(&co->lock);

  ret = co->tp->stop(co);
  (void)pbl_delayed_work_cancel_sync(&co->sdo.timeout);

  PBL_LOG_DBG("node %u stopped", co->cfg.node_id);

  return ret;
}

enum pbl_canopen_nmt_state pbl_canopen_nmt_state(struct pbl_canopen *co) {
  enum pbl_canopen_nmt_state state;

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  state = co->nmt;
  pbl_mutex_unlock(&co->lock);

  return state;
}

int pbl_canopen_od_read(struct pbl_canopen *co, uint16_t index, uint8_t subindex, void *data,
                        size_t len) {
  const struct pbl_canopen_od_entry *e = pbl_canopen__od_find(co->cfg.od, index, subindex);
  size_t size;

  if (e == nullptr) {
    return -ENOENT;
  }

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  size = pbl_canopen__od_len(e);
  if (len >= size) {
    memcpy(data, e->data, size);
  }
  pbl_mutex_unlock(&co->lock);

  return len >= size ? (int)size : -ENOSPC;
}

int pbl_canopen_od_write(struct pbl_canopen *co, uint16_t index, uint8_t subindex, const void *data,
                         size_t len) {
  const struct pbl_canopen_od_entry *e = pbl_canopen__od_find(co->cfg.od, index, subindex);

  if (e == nullptr) {
    return -ENOENT;
  }
  if (len > e->size || (len < e->size && e->type != PBL_CANOPEN_TYPE_VISIBLE_STRING)) {
    return -EINVAL;
  }

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  pbl_canopen__od_store(co, e, data, len);
  pbl_mutex_unlock(&co->lock);

  return 0;
}

int pbl_canopen_tpdo_request(struct pbl_canopen *co, uint16_t num) {
  int ret = -ENOENT;

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
#ifdef CONFIG_CANOPEN_CAN
  if (co->tp == &pbl_canopen__can) {
    ret = pbl_canopen__tpdo_request(co, num);
  }
#endif
  pbl_mutex_unlock(&co->lock);

  return ret;
}

int pbl_canopen_emcy_raise(struct pbl_canopen *co, uint16_t code, uint8_t reg,
                           const uint8_t *msef) {
  int ret;

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  ret = pbl_canopen__emcy_raise(co, code, reg, msef);
  pbl_mutex_unlock(&co->lock);

  return ret;
}

int pbl_canopen_emcy_clear(struct pbl_canopen *co, uint16_t code) {
  int ret;

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  ret = pbl_canopen__emcy_clear(co, code);
  pbl_mutex_unlock(&co->lock);

  return ret;
}

#if UNITTEST
void pbl_canopen_reset_for_test(void) {
  memset(&s_thread, 0, sizeof(s_thread));
  pbl_workq_init(&pbl_canopen__workq);
  s_thread_started = false;
}
#endif
