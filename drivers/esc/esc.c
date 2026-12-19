/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/esc/driver.h>
#include <pbl/util/misc.h>

PBL_DEVICE_CLASS_DEFINE(pbl_esc_class, "esc");

int pbl_esc_dev_init(const struct pbl_device *dev) {
  const struct pbl_esc *esc = PBL_CONTAINER_OF(dev, const struct pbl_esc, dev);

  return esc->ops->init(esc);
}

void pbl_esc_report_events(const struct pbl_esc *esc, uint32_t events) {
  struct pbl_esc_state *state = esc->state;

  if (state->cb != nullptr) {
    state->cb(esc, events, state->arg);
  }
}

static int prv_check(const struct pbl_esc *esc, uint16_t addr, size_t len) {
  if (!pbl_device_is_ready(&esc->dev)) {
    return -ENODEV;
  }
  if (len > esc->mem_size || addr > esc->mem_size - len) {
    return -EINVAL;
  }

  return 0;
}

int pbl_esc_read(const struct pbl_esc *esc, uint16_t addr, void *buf, size_t len) {
  int ret = prv_check(esc, addr, len);

  if (ret != 0 || len == 0U) {
    return ret;
  }

  (void)pbl_mutex_lock(&esc->state->lock, PBL_FOREVER);
  ret = esc->ops->read(esc, addr, buf, len);
  pbl_mutex_unlock(&esc->state->lock);

  return ret;
}

int pbl_esc_write(const struct pbl_esc *esc, uint16_t addr, const void *buf, size_t len) {
  int ret = prv_check(esc, addr, len);

  if (ret != 0 || len == 0U) {
    return ret;
  }

  (void)pbl_mutex_lock(&esc->state->lock, PBL_FOREVER);
  ret = esc->ops->write(esc, addr, buf, len);
  pbl_mutex_unlock(&esc->state->lock);

  return ret;
}

int pbl_esc_set_callback(const struct pbl_esc *esc, pbl_esc_callback_t cb, void *arg) {
  struct pbl_esc_state *state = esc->state;
  int ret;

  if (!pbl_device_is_ready(&esc->dev)) {
    return -ENODEV;
  }

  (void)pbl_mutex_lock(&state->lock, PBL_FOREVER);
  if (cb == nullptr) {
    ret = esc->ops->set_events(esc, false);
    state->cb = nullptr;
    state->arg = nullptr;
  } else {
    state->cb = cb;
    state->arg = arg;
    ret = esc->ops->set_events(esc, true);
    if (ret != 0) {
      state->cb = nullptr;
      state->arg = nullptr;
    }
  }
  pbl_mutex_unlock(&state->lock);

  return ret;
}

int pbl_esc_set_sii(const struct pbl_esc *esc, const void *sii, size_t len) {
  int ret;

  if (!pbl_device_is_ready(&esc->dev)) {
    return -ENODEV;
  }
  if (esc->ops->set_sii == nullptr) {
    return -ENOTSUP;
  }

  (void)pbl_mutex_lock(&esc->state->lock, PBL_FOREVER);
  ret = esc->ops->set_sii(esc, sii, len);
  pbl_mutex_unlock(&esc->state->lock);

  return ret;
}
