/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/watchdog.h>
#include <pbl/util/misc.h>

PBL_DEVICE_CLASS_DEFINE(pbl_watchdog_class, "watchdog");

int pbl_watchdog_dev_init(const struct pbl_device *dev) {
  const struct pbl_watchdog *wdt = PBL_CONTAINER_OF(dev, const struct pbl_watchdog, dev);

  if (wdt->ops->init == nullptr) {
    return 0;
  }

  return wdt->ops->init(wdt);
}

int pbl_watchdog_feed(const struct pbl_watchdog *wdt) {
  // A watchdog left running, as by the bootloader, is fed before its device is up
  if (!pbl_device_is_ready(&wdt->dev) &&
      ((wdt->ops->is_running == nullptr) || !wdt->ops->is_running(wdt))) {
    return -ENODEV;
  }

  return wdt->ops->feed(wdt);
}

int pbl_watchdog_start(const struct pbl_watchdog *wdt) {
  if (!pbl_device_is_ready(&wdt->dev)) {
    return -ENODEV;
  }

  if (wdt->ops->start == nullptr) {
    return -ENOTSUP;
  }

  return wdt->ops->start(wdt);
}

int pbl_watchdog_stop(const struct pbl_watchdog *wdt) {
  if (!pbl_device_is_ready(&wdt->dev)) {
    return -ENODEV;
  }

  if (wdt->ops->stop == nullptr) {
    return -ENOTSUP;
  }

  return wdt->ops->stop(wdt);
}

int pbl_watchdog_set_callback(const struct pbl_watchdog *wdt, pbl_watchdog_callback_t cb,
                              void *arg) {
  if (!pbl_device_is_ready(&wdt->dev)) {
    return -ENODEV;
  }

  if (wdt->ops->set_callback == nullptr) {
    return -ENOTSUP;
  }

  return wdt->ops->set_callback(wdt, cb, arg);
}

int pbl_watchdog_reset_cause(const struct pbl_watchdog *wdt, struct pbl_mcu_reboot_reason *cause) {
  if (!pbl_device_is_ready(&wdt->dev)) {
    return -ENODEV;
  }

  if (wdt->ops->reset_cause == nullptr) {
    return -ENOTSUP;
  }

  return wdt->ops->reset_cause(wdt, cause);
}
