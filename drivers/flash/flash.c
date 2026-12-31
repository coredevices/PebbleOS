/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "flash_priv.h"

#include <errno.h>
#include <inttypes.h>
#include <stdint.h>

#include <pbl/analytics/analytics.h>
#include <pbl/drivers/flash/driver.h>
#include <pbl/drivers/watchdog.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/reboot.h>
#include <pbl/kernel/sched.h>
#include <pbl/logging/logging.h>
#ifdef CONFIG_TASK_WDT
#include <pbl/task_wdt/task_wdt.h>
#endif
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_flash, CONFIG_DRIVER_FLASH_LOG_LEVEL);

PBL_DEVICE_CLASS_DEFINE(pbl_flash_class, "flash");

#define ERASED_BYTE       0xFFU
#define BLANK_CHECK_CHUNK 128U
#define ERASE_MAX_RETRIES 3U
// Time an erase gets to progress before a read or write suspends it
#define ERASE_MIN_SLICE_MS          100U
#define ERASE_RESUME_AFTER_READ_MS  5U
#define ERASE_RESUME_AFTER_WRITE_MS 50U
// A single erase unit taking longer than this stops being covered for the task watchdog
#define ERASE_UNIT_WDT_MAX_MS 5000U
// Time an erase that could not be suspended gets to end, with the device locked
#define ERASE_WAIT_MAX_MS 2000U
// Lets lower priority tasks run between erase units that do not wait
#define ERASE_YIELD_MS   4U
#define CD_ERASE_POLL_US 100U

static PBL_ALWAYS_INLINE bool prv_in_range(const struct pbl_flash *flash, uint32_t addr,
                                           size_t len) {
  return len <= flash->geometry->size && addr <= (flash->geometry->size - len);
}

static bool prv_is_protected(const struct pbl_flash *flash, uint32_t addr, size_t len) {
  const struct pbl_flash_state *st = flash->state;

  if (st->protect.enabled && addr < st->protect.end && (addr + len) > st->protect.start) {
    return true;
  }

  return st->locked.enabled && addr < st->locked.end && (addr + len) > st->locked.start;
}

static PBL_ALWAYS_INLINE bool prv_ready(const struct pbl_flash *flash) {
  return flash->state->coredump || (!flash->state->stopped && pbl_device_is_ready(&flash->dev));
}

// Returns 1 if blank, 0 if not, or a negative errno
static int prv_is_blank(const struct pbl_flash *flash, uint32_t addr, size_t len) {
  uint8_t buf[BLANK_CHECK_CHUNK];

  while (len > 0U) {
    size_t chunk = PBL_MIN(sizeof(buf), len);
    int ret;

    ret = flash->ops->read(flash, addr, buf, chunk);
    if (ret != 0) {
      PBL_LOG_ERR("Read of 0x%" PRIx32 " failed: %d", addr, ret);
      return ret;
    }

    for (size_t i = 0U; i < chunk; i++) {
      if (buf[i] != ERASED_BYTE) {
        return 0;
      }
    }

    addr += chunk;
    len -= chunk;
  }

  return 1;
}

static int prv_erase_wait_locked(const struct pbl_flash *flash) {
  struct pbl_flash_state *st = flash->state;
  uint32_t waited_ms = 0U;
  int ret;

  while ((ret = flash->ops->erase_status(flash)) == -EBUSY) {
    if (waited_ms >= ERASE_WAIT_MAX_MS) {
      ret = -ETIMEDOUT;
      break;
    }

    pbl_sleep_ms(1U);
    waited_ms++;
  }

  if (ret == -EAGAIN) {
    st->erase.suspended = true;
    return 0;
  }

  if (ret != 0) {
    PBL_LOG_ERR("Erase did not end: %d", ret);
    st->erase.error = ret;
    return ret;
  }

  st->erase.done = true;

  return 0;
}

// Fails if the array cannot be accessed: the erase could not be suspended and did not end
static int prv_erase_pause(const struct pbl_flash *flash) {
  struct pbl_flash_state *st = flash->state;
  int ret;

  if (!st->erase.in_progress || st->erase.suspended || st->erase.done ||
      flash->ops->erase_suspend == nullptr) {
    return 0;
  }

  // Without a minimum slice back-to-back accesses would starve the erase
  pbl_sleep_ms(ERASE_MIN_SLICE_MS);
#ifdef CONFIG_TASK_WDT
  pbl_task_wdt_feed_thread(st->erase.thread);
#endif

  ret = flash->ops->erase_suspend(flash);
  if (ret < 0) {
    PBL_LOG_ERR("Erase suspend failed: %d", ret);
    return prv_erase_wait_locked(flash);
  }

  if (ret > 0) {
    st->erase.done = true;
  } else {
    st->erase.suspended = true;
  }

  return 0;
}

static void prv_erase_resume(const struct pbl_flash *flash) {
  struct pbl_flash_state *st = flash->state;
  int ret;

  if (!st->erase.suspended) {
    return;
  }

  ret = flash->ops->erase_resume(flash);
  if (ret != 0) {
    PBL_LOG_ERR("Erase resume failed: %d", ret);
    st->erase.error = ret;
  }
  st->erase.suspended = false;
}

static void prv_resume(const struct pbl_flash *flash) {
  pbl_mutex_lock(&flash->state->lock, PBL_FOREVER);
  prv_erase_resume(flash);
  pbl_mutex_unlock(&flash->state->lock);
}

static void prv_resume_timer_fn(struct pbl_work *work) {
  prv_resume(PBL_CONTAINER_OF(work, struct pbl_flash_state, resume_timer.work)->flash);
}

static void prv_schedule_resume(const struct pbl_flash *flash, uint32_t delay_ms) {
  if (flash->state->erase.suspended) {
    pbl_delayed_work_reschedule(&pbl_sys_workq_high, &flash->state->resume_timer,
                                PBL_MSEC(delay_ms));
  }
}

static uint32_t prv_erase_unit(const struct pbl_flash *flash, uint32_t addr, uint32_t end) {
  const struct pbl_flash_geometry *geo = flash->geometry;

  if ((addr % geo->sector_size) == 0U && (end - addr) >= geo->sector_size) {
    return geo->sector_size;
  }

  return geo->subsector_size;
}

static void prv_erase_unit_done(const struct pbl_flash *flash) {
  struct pbl_flash_state *st = flash->state;

  PBL_ANALYTICS_ADD(flash_spi_erase_bytes, st->erase.unit);
  st->erase.next += st->erase.unit;
  st->erase.retries = 0U;
}

// Advances the erase by at most one hardware operation, returning the status once it is over
// or -EINPROGRESS with the time to wait before the next step in wait_ms (0: just yield).
static int prv_erase_step_locked(const struct pbl_flash *flash, uint32_t *wait_ms) {
  struct pbl_flash_state *st = flash->state;
  uint32_t addr;
  uint32_t unit;
  int ret;

  *wait_ms = 0U;

  if (st->erase.in_progress && st->erase.error != 0) {
    // The part may still hold the erase suspended: retrying could never complete
    st->erase.in_progress = false;
    st->erase.done = false;
    return st->erase.error;
  }

  if (st->erase.in_progress) {
    ret = flash->ops->erase_status(flash);
    if (ret == -EBUSY || ret == -EAGAIN) {
      *wait_ms = PBL_MAX(1U, st->erase.expected_ms / 8U);
      return -EINPROGRESS;
    }

    st->erase.in_progress = false;
    st->erase.done = false;

    if (ret == 0) {
      prv_erase_unit_done(flash);
    } else if (st->erase.retries < ERASE_MAX_RETRIES) {
      st->erase.retries++;
      PBL_LOG_DBG("Erase of 0x%" PRIx32 " failed (%d), retrying", st->erase.next, ret);
    } else {
      return ret;
    }
  }

  if (st->erase.next >= st->erase.end) {
    return 0;
  }

  if (st->stopped) {
    return -ENODEV;
  }

  addr = st->erase.next;
  unit = prv_erase_unit(flash, addr, st->erase.end);
  st->erase.unit = unit;

  if (prv_is_protected(flash, addr, unit)) {
    return -EACCES;
  }

  // Erasing a unit that could not be read is harmless
  if (prv_is_blank(flash, addr, unit) > 0) {
    st->erase.next += unit;
    return -EINPROGRESS;
  }

  ret = flash->ops->erase(flash, addr, unit);
  if (ret < 0) {
    return ret;
  }

  if (ret == 1 || flash->ops->erase_status == nullptr) {
    prv_erase_unit_done(flash);
    return -EINPROGRESS;
  }

  st->erase.in_progress = true;
  st->erase.expected_ms = (unit == flash->geometry->sector_size)
                              ? flash->geometry->sector_erase_ms
                              : flash->geometry->subsector_erase_ms;
  *wait_ms = PBL_MAX(1U, (st->erase.expected_ms * 7U) / 8U);

  return -EINPROGRESS;
}

static bool prv_erase_step(const struct pbl_flash *flash, uint32_t *wait_ms) {
  struct pbl_flash_state *st = flash->state;
  pbl_flash_erase_cb_t cb;
  void *arg;
  int ret;

  pbl_mutex_lock(&st->lock, PBL_FOREVER);
  ret = prv_erase_step_locked(flash, wait_ms);
  if (ret == -EINPROGRESS) {
    pbl_mutex_unlock(&st->lock);
    return false;
  }

  if (ret != 0) {
    PBL_LOG_ERR("Erase of 0x%" PRIx32 " failed: %d", st->erase.next, ret);
  }

  cb = st->erase.cb;
  arg = st->erase.arg;
  pbl_mutex_unlock(&st->lock);
  pbl_sem_give(&st->erase_sem);

  // No lock held, so that the callback can start another erase
  cb(ret, arg);

  return true;
}

static void prv_poll(const struct pbl_flash *flash) {
  uint32_t wait_ms;

  if (!prv_erase_step(flash, &wait_ms)) {
    pbl_delayed_work_reschedule(&pbl_sys_workq_high, &flash->state->poll_timer, PBL_MSEC(wait_ms));
  }
}

static void prv_poll_timer_fn(struct pbl_work *work) {
  prv_poll(PBL_CONTAINER_OF(work, struct pbl_flash_state, poll_timer.work)->flash);
}

static int prv_erase_check(const struct pbl_flash *flash, uint32_t addr, size_t *len) {
  const uint32_t subsector_size = flash->geometry->subsector_size;

  if (!prv_ready(flash)) {
    return -ENODEV;
  }

  if ((addr % subsector_size) != 0U) {
    return -EINVAL;
  }

  *len = PBL_DIV_ROUND_UP(*len, subsector_size) * subsector_size;
  if (!prv_in_range(flash, addr, *len)) {
    return -EINVAL;
  }

  return 0;
}

static int prv_erase_start(const struct pbl_flash *flash, uint32_t addr, size_t len,
                           pbl_flash_erase_cb_t cb, void *arg) {
  struct pbl_flash_state *st = flash->state;

  pbl_sem_take(&st->erase_sem, PBL_FOREVER);
  pbl_mutex_lock(&st->lock, PBL_FOREVER);

  if (prv_is_protected(flash, addr, len)) {
    pbl_mutex_unlock(&st->lock);
    pbl_sem_give(&st->erase_sem);
    PBL_LOG_ERR("Erase of protected 0x%" PRIx32, addr);
    return -EACCES;
  }

  st->erase.in_progress = false;
  st->erase.suspended = false;
  st->erase.done = false;
  st->erase.error = 0;
  st->erase.retries = 0U;
  st->erase.next = addr;
  st->erase.end = addr + len;
  st->erase.thread = pbl_thread_current();
  st->erase.cb = cb;
  st->erase.arg = arg;

  pbl_mutex_unlock(&st->lock);

  return 0;
}

static int prv_erase_coredump(const struct pbl_flash *flash, uint32_t addr, size_t len) {
  uint32_t end = addr + len;
  int ret;

  while (addr < end) {
    uint32_t unit = prv_erase_unit(flash, addr, end);

    if (prv_is_protected(flash, addr, unit)) {
      return -EACCES;
    }

#ifdef CONFIG_WATCHDOG
    (void)pbl_watchdog_feed(WATCHDOG);
#endif

    ret = flash->ops->erase(flash, addr, unit);
    if (ret < 0) {
      return ret;
    }

    if (ret == 0 && flash->ops->erase_status != nullptr) {
      while ((ret = flash->ops->erase_status(flash)) == -EBUSY) {
        pbl_busy_wait_us(CD_ERASE_POLL_US);
      }
      if (ret != 0) {
        return ret;
      }
    }

    addr += unit;
  }

#ifdef CONFIG_WATCHDOG
  (void)pbl_watchdog_feed(WATCHDOG);
#endif

  return 0;
}

static void prv_blocking_erase_cb(int status, void *arg) {
  *(int *)arg = status;
}

#ifdef CONFIG_FLASH_IDLE_PM
static bool s_idle_suspended;

static void prv_idle_enter(pbl_idle_state_id_t state, void *arg) {
  s_idle_suspended = pbl_flash_pm_suspend(FLASH) == 0;
}

static void prv_idle_exit(pbl_idle_state_id_t state, void *arg) {
  if (s_idle_suspended) {
    pbl_flash_pm_resume(FLASH);
  }
}

PBL_IDLE_HOOK_DEFINE(flash, prv_idle_enter, prv_idle_exit, nullptr);

// Worth it for an idle at least as long as the part takes to power down and back up
static void prv_idle_pm_init(const struct pbl_flash *flash) {
  uint32_t enter_us;
  uint32_t exit_us;

  if (flash != FLASH || flash->ops->pm_times == nullptr) {
    return;
  }

  flash->ops->pm_times(flash, &enter_us, &exit_us);
  pbl_idle_hook_set_times(PBL_IDLE_HOOK(flash), enter_us + exit_us, exit_us);
}
#endif // CONFIG_FLASH_IDLE_PM

int pbl_flash_dev_init(const struct pbl_device *dev) {
  const struct pbl_flash *flash = PBL_CONTAINER_OF(dev, const struct pbl_flash, dev);
  struct pbl_flash_state *st = flash->state;
  int ret;

  st->flash = flash;
  pbl_mutex_init(&st->lock);
  pbl_sem_init(&st->erase_sem, 1U, 1U);
  pbl_delayed_work_init(&st->poll_timer, prv_poll_timer_fn);
  pbl_delayed_work_init(&st->resume_timer, prv_resume_timer_fn);

  if (flash->ops->init == nullptr) {
    return 0;
  }

  pbl_mutex_lock(&st->lock, PBL_FOREVER);
  ret = flash->ops->init(flash);
  pbl_mutex_unlock(&st->lock);

#ifdef CONFIG_FLASH_IDLE_PM
  if (ret == 0) {
    prv_idle_pm_init(flash);
  }
#endif

  return ret;
}

int pbl_flash_coredump_init(const struct pbl_flash *flash) {
  flash->state->coredump = true;

  if (flash->ops->init == nullptr) {
    return 0;
  }

  return flash->ops->init(flash);
}

static void prv_flash_drain(const struct pbl_flash *flash, bool stop_now) {
  struct pbl_flash_state *st = flash->state;

  if (!pbl_device_is_ready(&flash->dev) || st->stopped) {
    return;
  }

  pbl_mutex_lock(&st->lock, PBL_FOREVER);
  if (st->erase.in_progress) {
    pbl_delayed_work_cancel(&st->resume_timer);
    prv_erase_resume(flash);
  }
  pbl_mutex_unlock(&st->lock);

  while (atomic_load(&st->erase.in_progress)) {
    pbl_sleep_ms(ERASE_YIELD_MS);
  }

  if (stop_now) {
    pbl_mutex_lock(&st->lock, PBL_FOREVER);
    if (flash->ops->stop != nullptr) {
      flash->ops->stop(flash);
    }
    st->stopped = true;
    pbl_mutex_unlock(&st->lock);
  }
}

void pbl_flash_stop(const struct pbl_flash *flash) {
  prv_flash_drain(flash, true);
}

static void prv_sys_off_prepare(enum pbl_sys_off_mode mode, void *user_data) {
  const struct pbl_device *dev;

  PBL_DEVICE_CLASS_FOREACH(&pbl_flash_class, dev) {
    // Under XIP, keep reads working and defer EX4B until the final restart/power-off
    // phase so threads executing from external flash cannot fault while PREPARE runs.
#ifdef CONFIG_MODDABLE_XIP
    prv_flash_drain(PBL_CONTAINER_OF(dev, const struct pbl_flash, dev), false);
#else
    pbl_flash_stop(PBL_CONTAINER_OF(dev, const struct pbl_flash, dev));
#endif
  }
}

#ifdef CONFIG_MODDABLE_XIP
static void prv_sys_off_final(enum pbl_sys_off_mode mode, void *user_data) {
  const struct pbl_device *dev;

  pbl_sched_lock();
  PBL_DEVICE_CLASS_FOREACH(&pbl_flash_class, dev) {
    const struct pbl_flash *flash = PBL_CONTAINER_OF(dev, const struct pbl_flash, dev);

    if (pbl_device_is_ready(&flash->dev) && !flash->state->stopped) {
      if (flash->ops->stop != nullptr) {
        flash->ops->stop(flash);
      }
      flash->state->stopped = true;
    }
  }
}

PBL_SYS_OFF_HANDLER_DEFINE(flash_restart_final, PBL_SYS_OFF_RESTART, PBL_SYS_OFF_PRIO_LOW,
                           prv_sys_off_final, nullptr);
PBL_SYS_OFF_HANDLER_DEFINE(flash_power_off_final, PBL_SYS_OFF_POWER_OFF, PBL_SYS_OFF_PRIO_LOW,
                           prv_sys_off_final, nullptr);
PBL_SYS_OFF_HANDLER_DEFINE(flash_power_cut_final, PBL_SYS_OFF_POWER_CUT, PBL_SYS_OFF_PRIO_LOW,
                           prv_sys_off_final, nullptr);
#endif

PBL_SYS_OFF_HANDLER_DEFINE(flash_restart, PBL_SYS_OFF_RESTART_PREPARE, PBL_SYS_OFF_PRIO_DEFAULT,
                           prv_sys_off_prepare, nullptr);
PBL_SYS_OFF_HANDLER_DEFINE(flash_power_off, PBL_SYS_OFF_POWER_OFF_PREPARE, PBL_SYS_OFF_PRIO_DEFAULT,
                           prv_sys_off_prepare, nullptr);

// Serializes an access that is neither a read, a write nor an erase of the array
int pbl_flash__access_begin(const struct pbl_flash *flash, uint32_t resume_ms) {
  struct pbl_flash_state *st = flash->state;
  int ret;

  if (!prv_ready(flash)) {
    return -ENODEV;
  }

  if (st->coredump) {
    return 0;
  }

  pbl_mutex_lock(&st->lock, PBL_FOREVER);
  ret = prv_erase_pause(flash);
  if (ret != 0) {
    pbl_mutex_unlock(&st->lock);
    return ret;
  }

  prv_schedule_resume(flash, resume_ms);

  return 0;
}

void pbl_flash__access_end(const struct pbl_flash *flash) {
  if (!flash->state->coredump) {
    pbl_mutex_unlock(&flash->state->lock);
  }
}

const struct pbl_flash_geometry *pbl_flash_get_geometry(const struct pbl_flash *flash) {
  return flash->geometry;
}

bool pbl_flash_needs_erase(const struct pbl_flash *flash) {
  return (flash->geometry->flags & PBL_FLASH_NO_ERASE) == 0U;
}

void pbl_flash_set_map(const struct pbl_flash *flash, const void *ptr, uint32_t len) {
  flash->state->map = ptr;
  flash->state->map_len = (ptr != nullptr) ? len : 0U;
}

struct unaligned_u32 {
  uint32_t v;
} __attribute__((packed));

// Word loads from the window: the library memcpy() copies one byte at a time
static void prv_map_copy(uint8_t *dst, const uint8_t *src, size_t len) {
  struct unaligned_u32 *d;
  const uint32_t *s;

  while (len > 0U && ((uintptr_t)src & 3U) != 0U) {
    *dst++ = *src++;
    len--;
  }

  d = (struct unaligned_u32 *)dst;
  s = (const uint32_t *)src;
  while (len >= 16U) {
    uint32_t w0 = s[0];
    uint32_t w1 = s[1];
    uint32_t w2 = s[2];
    uint32_t w3 = s[3];

    d[0].v = w0;
    d[1].v = w1;
    d[2].v = w2;
    d[3].v = w3;
    d += 4;
    s += 4;
    len -= 16U;
  }

  while (len >= 4U) {
    (d++)->v = *s++;
    len -= 4U;
  }

  dst = (uint8_t *)d;
  src = (const uint8_t *)s;
  while (len > 0U) {
    *dst++ = *src++;
    len--;
  }
}

int pbl_flash_read(const struct pbl_flash *flash, uint32_t addr, void *buf, size_t len) {
  struct pbl_flash_state *st = flash->state;
  int ret;

  if (!prv_ready(flash)) {
    return -ENODEV;
  }

  if (!prv_in_range(flash, addr, len)) {
    return -EINVAL;
  }

  if (len == 0U) {
    return 0;
  }

  if (st->coredump) {
    return flash->ops->read(flash, addr, buf, len);
  }

  pbl_mutex_lock(&st->lock, PBL_FOREVER);
  ret = prv_erase_pause(flash);
  if (ret != 0) {
    pbl_mutex_unlock(&st->lock);
    return ret;
  }

  prv_schedule_resume(flash, ERASE_RESUME_AFTER_READ_MS);

  if (addr < st->map_len && len <= st->map_len - addr) {
    prv_map_copy(buf, st->map + addr, len);
    ret = 0;
  } else {
    ret = flash->ops->read(flash, addr, buf, len);
  }
  pbl_mutex_unlock(&st->lock);

  if (ret != 0) {
    PBL_LOG_ERR("Read of 0x%" PRIx32 " failed: %d", addr, ret);
  }

  return ret;
}

int pbl_flash_write(const struct pbl_flash *flash, uint32_t addr, const void *buf, size_t len) {
  struct pbl_flash_state *st = flash->state;
  int ret;

  if (!prv_ready(flash)) {
    return -ENODEV;
  }

  if (!prv_in_range(flash, addr, len)) {
    return -EINVAL;
  }

  if (len == 0U) {
    return 0;
  }

  if (st->coredump) {
    if (prv_is_protected(flash, addr, len)) {
      return -EACCES;
    }

    return flash->ops->write(flash, addr, buf, len);
  }

  pbl_mutex_lock(&st->lock, PBL_FOREVER);

  if (prv_is_protected(flash, addr, len)) {
    pbl_mutex_unlock(&st->lock);
    PBL_LOG_ERR("Write to protected 0x%" PRIx32, addr);
    return -EACCES;
  }

  ret = prv_erase_pause(flash);
  if (ret != 0) {
    pbl_mutex_unlock(&st->lock);
    return ret;
  }

  prv_schedule_resume(flash, ERASE_RESUME_AFTER_WRITE_MS);
  PBL_ANALYTICS_ADD(flash_spi_write_bytes, len);
  ret = flash->ops->write(flash, addr, buf, len);
  pbl_mutex_unlock(&st->lock);

  if (ret != 0) {
    PBL_LOG_ERR("Write of 0x%" PRIx32 " failed: %d", addr, ret);
  }

  return ret;
}

int pbl_flash_erase(const struct pbl_flash *flash, uint32_t addr, size_t len) {
  struct pbl_flash_state *st = flash->state;
  int status = 0;
  uint32_t wait_ms;
#ifdef CONFIG_TASK_WDT
  uint32_t unit_waited_ms = 0U;
  uint32_t last_next = addr;
#endif
  uint32_t steps = 0U;
  int ret;

  ret = prv_erase_check(flash, addr, &len);
  if (ret != 0) {
    return ret;
  }

  if (len == 0U) {
    return 0;
  }

  if (st->coredump) {
    return prv_erase_coredump(flash, addr, len);
  }

  ret = prv_erase_start(flash, addr, len, prv_blocking_erase_cb, &status);
  if (ret != 0) {
    return ret;
  }

  while (!prv_erase_step(flash, &wait_ms)) {
    if (wait_ms > 0U) {
      pbl_sleep_ms(wait_ms);
    } else if ((++steps % 2U) == 0U) {
      pbl_sleep_ms(ERASE_YIELD_MS);
    }

    // The resume timer may be starved by this task
    if (pbl_delayed_work_is_pending(&st->resume_timer) &&
        pbl_ticks_to_ms(pbl_delayed_work_remaining(&st->resume_timer)) == 0U) {
      prv_resume(flash);
    }

#ifdef CONFIG_TASK_WDT
    if (st->erase.next != last_next) {
      last_next = st->erase.next;
      unit_waited_ms = 0U;
    } else {
      unit_waited_ms += wait_ms;
    }

    // Worn parts can take seconds per erase: only give up covering a unit that never completes
    if (unit_waited_ms < ERASE_UNIT_WDT_MAX_MS) {
      pbl_task_wdt_feed_self();
    }
#endif
  }

  return status;
}

int pbl_flash_erase_async(const struct pbl_flash *flash, uint32_t addr, size_t len,
                          pbl_flash_erase_cb_t cb, void *arg) {
  int ret;

  if (flash->state->coredump) {
    return -EPERM;
  }

  ret = prv_erase_check(flash, addr, &len);
  if (ret != 0) {
    return ret;
  }

  if (len == 0U) {
    cb(0, arg);
    return 0;
  }

  ret = prv_erase_start(flash, addr, len, cb, arg);
  if (ret != 0) {
    return ret;
  }

  prv_poll(flash);

  return 0;
}

bool pbl_flash_is_erased(const struct pbl_flash *flash, uint32_t addr, size_t len) {
  struct pbl_flash_state *st = flash->state;
  bool blank;

  if (!prv_ready(flash) || !prv_in_range(flash, addr, len)) {
    return false;
  }

  if (st->coredump) {
    return prv_is_blank(flash, addr, len) > 0;
  }

  pbl_mutex_lock(&st->lock, PBL_FOREVER);
  if (prv_erase_pause(flash) != 0) {
    pbl_mutex_unlock(&st->lock);
    return false;
  }

  prv_schedule_resume(flash, ERASE_RESUME_AFTER_READ_MS);
  blank = prv_is_blank(flash, addr, len) > 0;
  pbl_mutex_unlock(&st->lock);

  return blank;
}

int pbl_flash_protect(const struct pbl_flash *flash, uint32_t addr, size_t len) {
  struct pbl_flash_state *st = flash->state;

  if (!prv_in_range(flash, addr, len)) {
    return -EINVAL;
  }

  if (!st->coredump) {
    pbl_mutex_lock(&st->lock, PBL_FOREVER);
  }

  st->protect.start = addr;
  st->protect.end = addr + len;
  st->protect.enabled = true;

  if (!st->coredump) {
    pbl_mutex_unlock(&st->lock);
  }

  return 0;
}

int pbl_flash_unprotect(const struct pbl_flash *flash) {
  struct pbl_flash_state *st = flash->state;

  if (!st->coredump) {
    pbl_mutex_lock(&st->lock, PBL_FOREVER);
  }

  st->protect.enabled = false;

  if (!st->coredump) {
    pbl_mutex_unlock(&st->lock);
  }

  return 0;
}

int pbl_flash_lock_range(const struct pbl_flash *flash, uint32_t addr, size_t len) {
  struct pbl_flash_state *st = flash->state;
  int ret = 0;

  if (len == 0U || !prv_in_range(flash, addr, len)) {
    return -EINVAL;
  }

  if (!st->coredump) {
    pbl_mutex_lock(&st->lock, PBL_FOREVER);
  }

  if (st->locked.enabled) {
    ret = -EBUSY;
  } else {
    st->locked.start = addr;
    st->locked.end = addr + len;
    st->locked.enabled = true;
  }

  if (!st->coredump) {
    pbl_mutex_unlock(&st->lock);
  }

  return ret;
}

// An erase in progress keeps the flash and its controller powered
static bool prv_can_power_down(const struct pbl_flash *flash) {
  return pbl_device_is_ready(&flash->dev) && !flash->state->erase.in_progress;
}

void pbl_flash_power_down(const struct pbl_flash *flash, pbl_flash_pm_fn_t fn, void *arg) {
  if (flash->ops->power_down == nullptr || !prv_can_power_down(flash)) {
    fn(arg);
    return;
  }

  flash->ops->power_down(flash, fn, arg);
}

int pbl_flash_pm_suspend(const struct pbl_flash *flash) {
  if (flash->ops->pm_suspend == nullptr) {
    return -ENOTSUP;
  }

  if (!prv_can_power_down(flash)) {
    return -EBUSY;
  }

  return flash->ops->pm_suspend(flash);
}

void pbl_flash_pm_resume(const struct pbl_flash *flash) {
  flash->ops->pm_resume(flash);
}
