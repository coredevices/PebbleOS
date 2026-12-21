/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/rtc/driver.h>

PBL_DEVICE_CLASS_DEFINE(pbl_rtc_class, "rtc");

static void prv_lock(const struct pbl_rtc *rtc) {
  pbl_mutex_lock(&rtc->state->lock, PBL_FOREVER);
}

static void prv_unlock(const struct pbl_rtc *rtc) {
  pbl_mutex_unlock(&rtc->state->lock);
}

int pbl_rtc_init(const struct pbl_rtc *rtc) {
  return pbl_device_init(&rtc->dev);
}

int pbl_rtc_get_time(const struct pbl_rtc *rtc, time_t *t) {
  int ret;

  if (!pbl_device_is_ready(&rtc->dev)) {
    return -ENODEV;
  }

  prv_lock(rtc);
  ret = rtc->ops->get_time(rtc, t);
  prv_unlock(rtc);

  return ret;
}

int pbl_rtc_set_time(const struct pbl_rtc *rtc, time_t t) {
  int ret;

  if (!pbl_device_is_ready(&rtc->dev)) {
    return -ENODEV;
  }

  time_t min;
  time_t max;
  rtc->ops->get_range(rtc, &min, &max);
  if (t < min || t > max) {
    return -EINVAL;
  }

  prv_lock(rtc);
  ret = rtc->ops->set_time(rtc, t);
  prv_unlock(rtc);

  return ret;
}

void pbl_rtc_get_range(const struct pbl_rtc *rtc, time_t *min, time_t *max) {
  rtc->ops->get_range(rtc, min, max);
}

int pbl_rtc_set_alarm(const struct pbl_rtc *rtc, time_t t, pbl_rtc_alarm_callback_t cb,
                      void *user_data) {
  int ret;

  if (!pbl_device_is_ready(&rtc->dev)) {
    return -ENODEV;
  }

  if (rtc->ops->set_alarm == nullptr) {
    return -ENOTSUP;
  }

  prv_lock(rtc);
  ret = rtc->ops->set_alarm(rtc, t, cb, user_data);
  prv_unlock(rtc);

  return ret;
}

int pbl_rtc_cancel_alarm(const struct pbl_rtc *rtc) {
  int ret;

  if (!pbl_device_is_ready(&rtc->dev)) {
    return -ENODEV;
  }

  if (rtc->ops->cancel_alarm == nullptr) {
    return -ENOTSUP;
  }

  prv_lock(rtc);
  ret = rtc->ops->cancel_alarm(rtc);
  prv_unlock(rtc);

  return ret;
}
