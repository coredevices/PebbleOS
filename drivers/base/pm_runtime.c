/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/types.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/pm_runtime.h>
#include <pbl/util/math.h>

PBL_LOG_MODULE_DEFINE(pm, CONFIG_PM_LOG_LEVEL);

static void prv_scan(struct pbl_work *work);

// Serializes the callbacks of devices that may block
static PBL_MUTEX_DEFINE(s_lock);
static PBL_WORK_DEFINE(s_kick, prv_scan);
static PBL_DELAYED_WORK_DEFINE(s_timer, prv_scan);

static struct pbl_dev_pm_info *prv_pm(const struct pbl_device *dev) {
  return &dev->state->power;
}

static int prv_callback(const struct pbl_device *dev, bool suspend) {
  const struct pbl_dev_pm_ops *ops = (dev->cls != nullptr) ? dev->cls->pm : nullptr;
  int (*cb)(const struct pbl_device *dev);

  if (ops == nullptr) {
    return 0;
  }

  cb = suspend ? ops->runtime_suspend : ops->runtime_resume;

  return (cb != nullptr) ? cb(dev) : 0;
}

static void prv_queue_idle_locked(const struct pbl_device *dev) {
  struct pbl_dev_pm_info *pm = prv_pm(dev);

  if (!pm->enabled || pm->runtime_status != PBL_RPM_ACTIVE || pm->usage_count != 0U) {
    return;
  }

  pm->request_idle = 1U;
  (void)pbl_work_submit(&pbl_sys_workq, &s_kick);
}

static void prv_usage_inc_locked(struct pbl_dev_pm_info *pm) {
  PBL_ASSERTN(pm->usage_count != UINT8_MAX);
  pm->usage_count++;
}

static bool prv_usage_dec_locked(struct pbl_dev_pm_info *pm) {
  PBL_ASSERTN(pm->usage_count != 0U);
  return --pm->usage_count == 0U;
}

static void prv_set_active_locked(const struct pbl_device *dev) {
  struct pbl_dev_pm_info *pm = prv_pm(dev);

  pm->runtime_status = PBL_RPM_ACTIVE;
  if (dev->parent != nullptr) {
    struct pbl_dev_pm_info *ppm = prv_pm(dev->parent);

    PBL_ASSERTN(ppm->child_count != UINT8_MAX);
    ppm->child_count++;
  }
}

static void prv_set_suspended_locked(const struct pbl_device *dev) {
  struct pbl_dev_pm_info *pm = prv_pm(dev);

  pm->runtime_status = PBL_RPM_SUSPENDED;
  if (dev->parent != nullptr) {
    struct pbl_dev_pm_info *ppm = prv_pm(dev->parent);

    PBL_ASSERTN(ppm->child_count != 0U);
    if (--ppm->child_count == 0U) {
      prv_queue_idle_locked(dev->parent);
    }
  }
}

// With s_lock held, or with interrupts locked for an irq-safe device
static int prv_resume(const struct pbl_device *dev) {
  struct pbl_dev_pm_info *pm = prv_pm(dev);
  const struct pbl_device *parent = dev->parent;
  int ret;

  if (pm->runtime_status == PBL_RPM_ACTIVE) {
    return 0;
  }

  if (!pm->enabled) {
    return -EACCES;
  }

  if (parent != nullptr && prv_pm(parent)->enabled) {
    ret = prv_resume(parent);
    if (ret != 0) {
      return ret;
    }
  }

  pbl_irq_lock();
  pm->runtime_status = PBL_RPM_RESUMING;
  if (!pm->irq_safe) {
    pbl_irq_unlock();
  }

  ret = prv_callback(dev, false);

  if (!pm->irq_safe) {
    pbl_irq_lock();
  }
  if (ret == 0) {
    prv_set_active_locked(dev);
  } else {
    pm->runtime_status = PBL_RPM_SUSPENDED;
    if (parent != nullptr) {
      prv_queue_idle_locked(parent);
    }
  }
  pbl_irq_unlock();

  if (ret != 0) {
    PBL_LOG_ERR("%s: resume failed (%d)", pbl_device_name(dev), ret);
  }

  return ret;
}

// Same locking as prv_resume(). Returns the ticks left of the autosuspend delay, 0 once handled.
static pbl_tick_t prv_try_suspend(const struct pbl_device *dev, int *res) {
  struct pbl_dev_pm_info *pm = prv_pm(dev);
  int ret;

  *res = 0;

  pbl_irq_lock();
  if (!pm->enabled || pm->runtime_status != PBL_RPM_ACTIVE || pm->usage_count != 0U ||
      pm->child_count != 0U) {
    pbl_irq_unlock();
    return 0U;
  }

  if (pm->use_autosuspend) {
    pbl_tick_t elapsed = (uint32_t)pbl_uptime_ticks() - pm->last_busy;
    pbl_tick_t delay = pbl_ms_to_ticks(pm->autosuspend_delay_ms);

    if (elapsed < delay) {
      pbl_irq_unlock();
      return delay - elapsed;
    }
  }

  pm->runtime_status = PBL_RPM_SUSPENDING;
  if (!pm->irq_safe) {
    pbl_irq_unlock();
  }

  ret = prv_callback(dev, true);

  if (!pm->irq_safe) {
    pbl_irq_lock();
  }
  if (ret == 0) {
    prv_set_suspended_locked(dev);
  } else {
    pm->runtime_status = PBL_RPM_ACTIVE;
  }
  pbl_irq_unlock();

  if (ret != 0 && ret != -EBUSY && ret != -EAGAIN) {
    PBL_LOG_ERR("%s: suspend failed (%d)", pbl_device_name(dev), ret);
  }

  *res = ret;

  return 0U;
}

static pbl_tick_t prv_idle(const struct pbl_device *dev, int *res) {
  pbl_tick_t wait;

  if (prv_pm(dev)->irq_safe) {
    return prv_try_suspend(dev, res);
  }

  PBL_ASSERTN(!pbl_in_isr());
  (void)pbl_mutex_lock(&s_lock, PBL_FOREVER);
  wait = prv_try_suspend(dev, res);
  pbl_mutex_unlock(&s_lock);

  return wait;
}

static void prv_scan(struct pbl_work *work) {
  pbl_tick_t next = 0U;

  (void)work;

  (void)pbl_mutex_lock(&s_lock, PBL_FOREVER);

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_device *const, devices, it) {
    struct pbl_dev_pm_info *pm = prv_pm(*it);
    pbl_tick_t wait;
    bool pending;
    int res;

    pbl_irq_lock();
    pending = pm->request_idle;
    pm->request_idle = 0U;
    pbl_irq_unlock();

    if (!pending) {
      continue;
    }

    wait = prv_try_suspend(*it, &res);
    if (wait != 0U) {
      pbl_irq_lock();
      pm->request_idle = 1U;
      pbl_irq_unlock();
      next = (next == 0U) ? wait : PBL_MIN(next, wait);
    }
  }

  pbl_mutex_unlock(&s_lock);

  if (next != 0U) {
    (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &s_timer, PBL_TICKS(next));
  }
}

// Takes a reference whether powering up succeeds or not, for references held for good
static void prv_get_sync(const struct pbl_device *dev) {
  if (pbl_pm_runtime_resume_and_get(dev) != 0) {
    pbl_pm_runtime_get_noresume(dev);
  }
}

int pbl_pm_runtime_resume_and_get(const struct pbl_device *dev) {
  struct pbl_dev_pm_info *pm = prv_pm(dev);
  int ret;

  pbl_irq_lock();
  if (pm->runtime_status == PBL_RPM_ACTIVE) {
    prv_usage_inc_locked(pm);
    pbl_irq_unlock();
    return 0;
  }

  if (pm->irq_safe) {
    prv_usage_inc_locked(pm);
    ret = prv_resume(dev);
    if (ret != 0) {
      (void)prv_usage_dec_locked(pm);
    }
    pbl_irq_unlock();
    return ret;
  }
  pbl_irq_unlock();

  PBL_ASSERTN(!pbl_in_isr());
  (void)pbl_mutex_lock(&s_lock, PBL_FOREVER);

  pbl_irq_lock();
  prv_usage_inc_locked(pm);
  pbl_irq_unlock();

  ret = prv_resume(dev);
  if (ret != 0) {
    pbl_irq_lock();
    (void)prv_usage_dec_locked(pm);
    pbl_irq_unlock();
  }

  pbl_mutex_unlock(&s_lock);

  return ret;
}

void pbl_pm_runtime_get_noresume(const struct pbl_device *dev) {
  pbl_irq_lock();
  prv_usage_inc_locked(prv_pm(dev));
  pbl_irq_unlock();
}

void pbl_pm_runtime_put(const struct pbl_device *dev) {
  pbl_irq_lock();
  if (prv_usage_dec_locked(prv_pm(dev))) {
    prv_queue_idle_locked(dev);
  }
  pbl_irq_unlock();
}

int pbl_pm_runtime_put_sync(const struct pbl_device *dev) {
  bool idle;
  int res;

  pbl_irq_lock();
  idle = prv_usage_dec_locked(prv_pm(dev));
  pbl_irq_unlock();

  if (!idle) {
    return 0;
  }

  if (prv_idle(dev, &res) != 0U) {
    pbl_pm_request_idle(dev);
  }

  return res;
}

void pbl_pm_runtime_put_noidle(const struct pbl_device *dev) {
  pbl_irq_lock();
  (void)prv_usage_dec_locked(prv_pm(dev));
  pbl_irq_unlock();
}

void pbl_pm_runtime_put_autosuspend(const struct pbl_device *dev) {
  pbl_pm_runtime_mark_last_busy(dev);
  pbl_pm_runtime_put(dev);
}

void pbl_pm_runtime_mark_last_busy(const struct pbl_device *dev) {
  prv_pm(dev)->last_busy = (uint32_t)pbl_uptime_ticks();
}

void pbl_pm_runtime_use_autosuspend(const struct pbl_device *dev) {
  pbl_irq_lock();
  prv_pm(dev)->use_autosuspend = 1U;
  pbl_irq_unlock();
}

void pbl_pm_runtime_set_autosuspend_delay(const struct pbl_device *dev, uint16_t ms) {
  pbl_irq_lock();
  prv_pm(dev)->autosuspend_delay_ms = ms;
  pbl_irq_unlock();
}

void pbl_pm_runtime_set_active(const struct pbl_device *dev) {
  pbl_irq_lock();
  if (prv_pm(dev)->runtime_status != PBL_RPM_ACTIVE) {
    prv_set_active_locked(dev);
  }
  pbl_irq_unlock();
}

void pbl_pm_runtime_enable(const struct pbl_device *dev) {
  pbl_irq_lock();
  prv_pm(dev)->enabled = 1U;
  pbl_irq_unlock();
}

void pbl_pm_runtime_disable(const struct pbl_device *dev) {
  struct pbl_dev_pm_info *pm = prv_pm(dev);

  PBL_ASSERTN(!pbl_in_isr());
  (void)pbl_mutex_lock(&s_lock, PBL_FOREVER);
  pbl_irq_lock();
  pm->enabled = 0U;
  pm->request_idle = 0U;
  pbl_irq_unlock();
  pbl_mutex_unlock(&s_lock);
}

void pbl_pm_runtime_irq_safe(const struct pbl_device *dev) {
  const struct pbl_device *parent = dev->parent;

  pbl_irq_lock();
  prv_pm(dev)->irq_safe = 1U;
  pbl_irq_unlock();

  // Its callbacks could not be called with interrupts locked
  if (parent != nullptr && !prv_pm(parent)->irq_safe) {
    prv_get_sync(parent);
  }
}

void pbl_pm_runtime_forbid(const struct pbl_device *dev) {
  struct pbl_dev_pm_info *pm = prv_pm(dev);

  pbl_irq_lock();
  if (pm->forbidden) {
    pbl_irq_unlock();
    return;
  }
  pm->forbidden = 1U;
  pbl_irq_unlock();

  prv_get_sync(dev);
}

void pbl_pm_runtime_allow(const struct pbl_device *dev) {
  struct pbl_dev_pm_info *pm = prv_pm(dev);

  pbl_irq_lock();
  if (pm->forbidden) {
    pm->forbidden = 0U;
    if (prv_usage_dec_locked(pm)) {
      prv_queue_idle_locked(dev);
    }
  }
  pbl_irq_unlock();
}

void pbl_pm_request_idle(const struct pbl_device *dev) {
  pbl_irq_lock();
  prv_queue_idle_locked(dev);
  pbl_irq_unlock();
}

enum pbl_rpm_status pbl_pm_runtime_status(const struct pbl_device *dev) {
  return (enum pbl_rpm_status)prv_pm(dev)->runtime_status;
}
