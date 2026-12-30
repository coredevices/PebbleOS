/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/input/driver.h>

PBL_DEVICE_CLASS_DEFINE(pbl_input_class, "input");

int pbl_input_inhibit(const struct pbl_input *input) {
  int ret = 0;

  if (!pbl_device_is_ready(&input->dev)) {
    return -ENODEV;
  }

  if (input->ops == nullptr) {
    return -ENOTSUP;
  }

  pbl_mutex_lock(&input->state->lock, PBL_FOREVER);
  if (!input->state->inhibited) {
    ret = input->ops->inhibit(input);
  }
  if (ret == 0) {
    input->state->inhibited = true;
  }
  pbl_mutex_unlock(&input->state->lock);

  return ret;
}

int pbl_input_uninhibit(const struct pbl_input *input) {
  int ret = 0;

  if (!pbl_device_is_ready(&input->dev)) {
    return -ENODEV;
  }

  if (input->ops == nullptr) {
    return -ENOTSUP;
  }

  pbl_mutex_lock(&input->state->lock, PBL_FOREVER);
  if (input->state->inhibited) {
    ret = input->ops->uninhibit(input);
  }
  if (ret == 0) {
    input->state->inhibited = false;
  }
  pbl_mutex_unlock(&input->state->lock);

  return ret;
}

bool pbl_input_is_inhibited(const struct pbl_input *input) {
  bool inhibited;

  pbl_mutex_lock(&input->state->lock, PBL_FOREVER);
  inhibited = input->state->inhibited;
  pbl_mutex_unlock(&input->state->lock);

  return inhibited;
}
