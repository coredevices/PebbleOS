/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/haptics/driver.h>
#include <pbl/drivers/haptics/sim.h>

static uint8_t s_amplitude;
static pbl_haptics_sim_observer_t s_observer;
static void *s_observer_arg;

void pbl_haptics_sim_set_observer(const struct pbl_haptics *haptics,
                                  pbl_haptics_sim_observer_t observer, void *arg) {
  pbl_mutex_lock(&haptics->state->lock, PBL_FOREVER);
  s_observer = observer;
  s_observer_arg = arg;
  pbl_mutex_unlock(&haptics->state->lock);
}

uint8_t pbl_haptics_sim_get_amplitude(const struct pbl_haptics *haptics) {
  return s_amplitude;
}

static int prv_set(const struct pbl_haptics *haptics, uint8_t amplitude) {
  if (s_amplitude == amplitude) {
    return 0;
  }

  s_amplitude = amplitude;
  if (s_observer != nullptr) {
    s_observer(haptics, amplitude, s_observer_arg);
  }

  return 0;
}

static int prv_init(const struct pbl_haptics *haptics) {
  s_amplitude = 0U;

  return 0;
}

static int prv_on(const struct pbl_haptics *haptics, uint8_t amplitude) {
  return prv_set(haptics, amplitude);
}

static int prv_off(const struct pbl_haptics *haptics) {
  return prv_set(haptics, 0U);
}

static const struct pbl_haptics_ops s_ops = {
  .init = prv_init,
  .on = prv_on,
  .off = prv_off,
};

PBL_HAPTICS_STATE_DEFINE(pbl_haptics_sim);
const struct pbl_haptics pbl_haptics_sim =
    PBL_HAPTICS_INIT(pbl_haptics_sim, "haptics", nullptr, &s_ops,
                     .actuator = PBL_HAPTICS_ACTUATOR_ERM, .caps = PBL_HAPTICS_CAP_AMPLITUDE);
PBL_DEVICE_REGISTER(pbl_haptics_sim, &pbl_haptics_sim.dev);
