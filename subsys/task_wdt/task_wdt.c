/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <pbl/drivers/watchdog.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/debug.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/types.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/task_wdt/task_wdt.h>
#include <pbl/util/math.h>

PBL_LOG_MODULE_DEFINE(task_wdt, CONFIG_TASK_WDT_LOG_LEVEL);

#define NUM_CHANNELS CONFIG_TASK_WDT_CHANNELS
static_assert(NUM_CHANNELS <= 8, "the channels are reported as 8-bit masks");
#ifdef CONFIG_WATCHDOG
static_assert(CONFIG_TASK_WDT_CHECK_PERIOD_MS < CONFIG_WATCHDOG_TIMEOUT_MS / 2,
              "the hardware watchdog must outlast the check period");
#endif

struct channel {
  struct pbl_thread *thread;
  pbl_tick_t timeout;
  pbl_tick_t deadline;
  pbl_tick_t expired_since;
  pbl_task_wdt_callback_t callback;
  void *user_data;
  bool active;
  bool waiting;
  bool woken;
  bool expired;
};

// The thread may exit once the channel is deleted: what is reported of it is copied
struct expired {
  int id;
  struct pbl_thread *thread;
  char name[PBL_THREAD_NAME_LEN];
  struct pbl_thread_saved_regs regs;
  pbl_prio_t prio;
  uint32_t since_feed_ms;
  pbl_tick_t expired_for;
  pbl_task_wdt_callback_t callback;
  void *user_data;
};

static struct channel s_channels[NUM_CHANNELS];
static bool s_suspended;
static bool s_suspend_timed;
static pbl_tick_t s_suspend_until;
static bool s_stalled;
#ifdef CONFIG_DEBUGGER_AWARE
static bool s_debugger;
#endif

static struct pbl_thread s_thread;
PBL_THREAD_STACK_DEFINE(s_stack, CONFIG_TASK_WDT_THREAD_STACK_SIZE);

static inline bool prv_reached(pbl_tick_t now, pbl_tick_t when) {
  return (int32_t)(now - when) >= 0;
}

static void prv_feed_locked(struct channel *ch, pbl_tick_t now) {
  ch->deadline = now + ch->timeout;
  ch->expired = false;
}

//! A waiting thread is idle only while blocked: once woken it must run within
//! its timeout like a busy one, or a starved thread would never expire.
static bool prv_idle_locked(struct channel *ch, pbl_tick_t now) {
  if (!ch->waiting) {
    return false;
  }
  if (pbl_thread_state(ch->thread) != PBL_THREAD_READY) {
    ch->woken = false;
    return true;
  }
  if (!ch->woken) {
    ch->woken = true;
    prv_feed_locked(ch, now);
  }
  return false;
}

static void prv_feed_all_locked(pbl_tick_t now) {
  for (int i = 0; i < NUM_CHANNELS; i++) {
    if (s_channels[i].active) {
      prv_feed_locked(&s_channels[i], now);
    }
  }
}

static bool prv_valid(int channel_id) {
  return channel_id >= 0 && channel_id < NUM_CHANNELS && s_channels[channel_id].active;
}

static size_t prv_collect_expired(struct expired *expired, uint8_t *fed_mask,
                                  uint8_t *active_mask) {
  size_t num_expired = 0;
  pbl_tick_t now = pbl_uptime_ticks();

  *fed_mask = 0;
  *active_mask = 0;

  pbl_irq_lock();
  if (s_suspended && s_suspend_timed && prv_reached(now, s_suspend_until)) {
    s_suspended = false;
  }
  if (s_suspended) {
    prv_feed_all_locked(now);
  }
  for (int i = 0; i < NUM_CHANNELS; i++) {
    struct channel *ch = &s_channels[i];
    if (!ch->active) {
      continue;
    }
    *active_mask |= 1u << i;
    if (prv_idle_locked(ch, now) || !prv_reached(now, ch->deadline)) {
      *fed_mask |= 1u << i;
      continue;
    }
    if (!ch->expired) {
      ch->expired = true;
      ch->expired_since = now;
    }
    pbl_tick_t overdue = now - ch->deadline;
    struct expired *e = &expired[num_expired++];
    *e = (struct expired){
      .id = i,
      .thread = ch->thread,
      .prio = pbl_thread_prio_get(ch->thread),
      .since_feed_ms = pbl_ticks_to_ms(ch->timeout + overdue),
      .expired_for = now - ch->expired_since,
      .callback = ch->callback,
      .user_data = ch->user_data,
    };
    strncpy(e->name, pbl_thread_name(ch->thread), sizeof(e->name) - 1);
    pbl_thread_saved_regs(ch->thread, &e->regs);
  }
  pbl_irq_unlock();

  return num_expired;
}

static bool prv_still_expired(const struct expired *e) {
  pbl_irq_lock();
  const struct channel *ch = &s_channels[e->id];
  bool same = ch->active && ch->thread == e->thread && ch->callback == e->callback &&
              ch->user_data == e->user_data;
  pbl_irq_unlock();

  return same;
}

PBL_WEAK void pbl_task_wdt_stalled(const struct pbl_task_wdt_stall *stall) {
}

PBL_WEAK void pbl_task_wdt_recovered(void) {
}

[[noreturn]] PBL_WEAK void pbl_task_wdt_expired(void) {
  pbl_panic("Task watchdog expired");
}

//! Logs every expired channel, gives each callback a chance to recover the
//! thread and reports the highest-priority stuck thread, which is the most
//! likely culprit when several are stuck.
//! @return the longest time since a check first found a channel expired.
static pbl_tick_t prv_report(const struct expired *expired, size_t num_expired, uint8_t fed_mask,
                             uint8_t active_mask) {
  struct pbl_task_wdt_stall stall = {
    .fed_mask = fed_mask,
    .active_mask = active_mask,
  };
  pbl_prio_t worst_prio = 0;
  bool have_worst = false;
  pbl_tick_t max_expired_for = 0;

  PBL_LOG_SYNC_WRN("Task watchdog: channels fed 0x%" PRIx8 " active 0x%" PRIx8, fed_mask,
                   active_mask);

  for (size_t i = 0; i < num_expired; i++) {
    const struct expired *e = &expired[i];

    PBL_LOG_SYNC_WRN("<%s> not fed for %" PRIu32 " ms: PC %p LR %p", e->name, e->since_feed_ms,
                     (void *)e->regs.pc, (void *)e->regs.lr);

    void *work = (e->callback && prv_still_expired(e)) ? e->callback(e->id, e->user_data) : nullptr;
    if (work) {
      PBL_LOG_SYNC_WRN("<%s> running %p", e->name, work);
    }

    if (!have_worst || e->prio > worst_prio) {
      have_worst = true;
      worst_prio = e->prio;
      stall.pc = e->regs.pc;
      stall.lr = e->regs.lr;
      stall.work = work;
    }
    if (e->expired_for > max_expired_for) {
      max_expired_for = e->expired_for;
    }
  }

  pbl_task_wdt_stalled(&stall);

  return max_expired_for;
}

//! Whether a debugger is attached, stopping the hardware watchdog meanwhile when it would keep
//! counting while the CPU is stopped.
static bool prv_debugger_attached(void) {
#ifdef CONFIG_DEBUGGER_AWARE
  bool attached = pbl_debugger_attached();
  if (attached != s_debugger) {
    s_debugger = attached;
    if (attached) {
      PBL_LOG_SYNC_INFO("Task watchdog: debugger attached, not resetting");
#ifdef CONFIG_WATCHDOG_RUNS_WHILE_HALTED
      (void)pbl_watchdog_stop(WATCHDOG);
#endif
    } else {
      PBL_LOG_SYNC_INFO("Task watchdog: debugger detached");
#ifdef CONFIG_WATCHDOG_RUNS_WHILE_HALTED
      (void)pbl_watchdog_start(WATCHDOG);
#endif
    }
  }
  return attached;
#else
  return false;
#endif
}

static void prv_feed_hw(bool debugger) {
#ifdef CONFIG_WATCHDOG_RUNS_WHILE_HALTED
  // Stopped for the debugger: feeding restarts it
  if (debugger) {
    return;
  }
#else
  (void)debugger;
#endif
#ifdef CONFIG_WATCHDOG
  (void)pbl_watchdog_feed(WATCHDOG);
#endif
}

static uint32_t prv_check(void) {
  struct expired expired[NUM_CHANNELS];
  uint8_t fed_mask;
  uint8_t active_mask;
  bool debugger = prv_debugger_attached();

  size_t num_expired = prv_collect_expired(expired, &fed_mask, &active_mask);
  if (num_expired == 0) {
    if (s_stalled) {
      s_stalled = false;
      pbl_task_wdt_recovered();
      PBL_LOG_SYNC_WRN("Task watchdog: recovered from a stall");
    }
    prv_feed_hw(debugger);
    return CONFIG_TASK_WDT_CHECK_PERIOD_MS;
  }

  s_stalled = true;
  pbl_tick_t expired_for = prv_report(expired, num_expired, fed_mask, active_mask);
  if (expired_for >= pbl_ms_to_ticks(CONFIG_TASK_WDT_GRACE_MS)) {
#ifdef CONFIG_WATCHDOG
    if (debugger) {
      PBL_LOG_SYNC_ERR("Task watchdog: expired, not resetting (debugger attached)");
    } else {
      // The orderly teardown pbl_reboot() performs from thread context could
      // block on the stuck thread and lose the core dump; a locked-out
      // scheduler makes it skip straight to the dump.
      pbl_irq_lock();
      pbl_task_wdt_expired();
    }
#else
    PBL_LOG_SYNC_ERR("Task watchdog: expired, not resetting (CONFIG_WATCHDOG=n)");
#endif
  }
  prv_feed_hw(debugger);
  return PBL_MIN(CONFIG_TASK_WDT_GRACE_MS, CONFIG_TASK_WDT_CHECK_PERIOD_MS);
}

static void prv_thread_entry(void *arg) {
  uint32_t sleep_ms = CONFIG_TASK_WDT_CHECK_PERIOD_MS;

  for (;;) {
    pbl_thread_sleep(PBL_MSEC(sleep_ms));
    sleep_ms = prv_check();
  }
}

void pbl_task_wdt_init(void) {
  pbl_irq_lock();
  prv_feed_all_locked(pbl_uptime_ticks());
  pbl_irq_unlock();

  struct pbl_thread_attr attr = {
    .name = "TaskWDT",
    .entry = prv_thread_entry,
    .prio = CONFIG_TASK_WDT_THREAD_PRIO,
    .privileged = true,
    .stack = s_stack,
    .stack_size = sizeof(s_stack),
  };
  PBL_ASSERTN(pbl_thread_create(&s_thread, &attr) == 0);
}

int pbl_task_wdt_add(struct pbl_thread *thread, uint32_t timeout_ms,
                     pbl_task_wdt_callback_t callback, void *user_data) {
  int id = -ENOMEM;

  if (!thread) {
    thread = pbl_thread_current();
  }

  pbl_irq_lock();
  for (int i = 0; i < NUM_CHANNELS; i++) {
    struct channel *ch = &s_channels[i];
    if (ch->active) {
      continue;
    }
    *ch = (struct channel){
      .thread = thread,
      .timeout = pbl_ms_to_ticks(timeout_ms),
      .callback = callback,
      .user_data = user_data,
      .active = true,
    };
    prv_feed_locked(ch, pbl_uptime_ticks());
    id = i;
    break;
  }
  pbl_irq_unlock();

  return id;
}

int pbl_task_wdt_delete(int channel_id) {
  int rc = 0;

  pbl_irq_lock();
  if (prv_valid(channel_id)) {
    s_channels[channel_id].active = false;
  } else {
    rc = -EINVAL;
  }
  pbl_irq_unlock();

  return rc;
}

int pbl_task_wdt_feed(int channel_id) {
  int rc = 0;

  pbl_irq_lock();
  if (prv_valid(channel_id)) {
    prv_feed_locked(&s_channels[channel_id], pbl_uptime_ticks());
  } else {
    rc = -EINVAL;
  }
  pbl_irq_unlock();

  return rc;
}

void pbl_task_wdt_feed_thread(struct pbl_thread *thread) {
  if (!thread) {
    return;
  }

  pbl_irq_lock();
  pbl_tick_t now = pbl_uptime_ticks();
  for (int i = 0; i < NUM_CHANNELS; i++) {
    struct channel *ch = &s_channels[i];
    if (ch->active && ch->thread == thread) {
      prv_feed_locked(ch, now);
    }
  }
  pbl_irq_unlock();
}

void pbl_task_wdt_set_waiting(bool waiting) {
  struct pbl_thread *thread = pbl_thread_current();

  pbl_irq_lock();
  pbl_tick_t now = pbl_uptime_ticks();
  for (int i = 0; i < NUM_CHANNELS; i++) {
    struct channel *ch = &s_channels[i];
    if (ch->active && ch->thread == thread) {
      ch->waiting = waiting;
      ch->woken = false;
      prv_feed_locked(ch, now);
    }
  }
  pbl_irq_unlock();
}

void pbl_task_wdt_feed_self(void) {
  pbl_task_wdt_feed_thread(pbl_thread_current());
}

void pbl_task_wdt_feed_all(void) {
  pbl_irq_lock();
  prv_feed_all_locked(pbl_uptime_ticks());
  pbl_irq_unlock();
}

void pbl_task_wdt_suspend(uint32_t timeout_ms) {
  pbl_irq_lock();
  pbl_tick_t now = pbl_uptime_ticks();
  s_suspended = true;
  s_suspend_timed = timeout_ms != 0;
  s_suspend_until = now + pbl_ms_to_ticks(timeout_ms);
  prv_feed_all_locked(now);
  pbl_irq_unlock();
}

void pbl_task_wdt_resume(void) {
  pbl_irq_lock();
  s_suspended = false;
  prv_feed_all_locked(pbl_uptime_ticks());
  pbl_irq_unlock();
}

#if UNITTEST
void pbl_task_wdt_reset_for_test(void) {
  memset(s_channels, 0, sizeof(s_channels));
  memset(&s_thread, 0, sizeof(s_thread));
  s_suspended = false;
  s_suspend_timed = false;
  s_suspend_until = 0;
  s_stalled = false;
}
#endif

static void prv_workq_wait(struct pbl_workq *q, bool waiting) {
  pbl_task_wdt_set_waiting(waiting);
}

static void prv_workq_done(struct pbl_workq *q) {
  pbl_task_wdt_feed_self();
}

static const struct pbl_workq_ops s_workq_ops = {
  .wait = prv_workq_wait,
  .done = prv_workq_done,
};

static void *prv_workq_expired(int channel_id, void *user_data) {
  return pbl_workq_current_fn(user_data);
}

int pbl_task_wdt_add_workq(struct pbl_workq *q, uint32_t timeout_ms,
                           pbl_task_wdt_callback_t callback, void *user_data) {
  struct pbl_thread *thread = pbl_workq_get_thread(q);
  if (thread == nullptr) {
    return -EINVAL;
  }

  const int channel_id =
      pbl_task_wdt_add(thread, timeout_ms, callback != nullptr ? callback : prv_workq_expired,
                       callback != nullptr ? user_data : q);

  if (channel_id >= 0) {
    pbl_workq_set_ops(q, &s_workq_ops);
  }
  return channel_id;
}
