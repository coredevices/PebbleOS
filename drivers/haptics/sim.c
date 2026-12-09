/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/haptics/driver.h>
#include <pbl/drivers/haptics/sim.h>

static int8_t s_strength;
static pbl_haptics_sim_observer_t s_observer;
static void *s_observer_arg;

void pbl_haptics_sim_set_observer(const struct pbl_haptics *vibe,
                                  pbl_haptics_sim_observer_t observer, void *arg) {
  pbl_mutex_lock(&vibe->state->lock, PBL_FOREVER);
  s_observer = observer;
  s_observer_arg = arg;
  pbl_mutex_unlock(&vibe->state->lock);
}

int8_t pbl_haptics_sim_get_strength(const struct pbl_haptics *vibe) {
  return s_strength;
}

static int prv_set(const struct pbl_haptics *vibe, int8_t strength) {
  if (s_strength == strength) {
    return 0;
  }

  s_strength = strength;

  if (s_observer != nullptr) {
    s_observer(vibe, strength, s_observer_arg);
  }

  return 0;
}

static int prv_init(const struct pbl_haptics *vibe) {
  s_strength = 0;

  return 0;
}

static int prv_start(const struct pbl_haptics *vibe, int8_t strength) {
  return prv_set(vibe, strength);
}

static int prv_stop(const struct pbl_haptics *vibe) {
  return prv_set(vibe, 0);
}

static const struct pbl_haptics_ops s_ops = {
  .init = prv_init,
  .start = prv_start,
  .stop = prv_stop,
};

PBL_HAPTICS_STATE_DEFINE(pbl_haptics_sim);
const struct pbl_haptics pbl_haptics_sim =
    PBL_HAPTICS_INIT(pbl_haptics_sim, "vibe", nullptr, &s_ops, VIBE_STRENGTH_OFF);
PBL_DEVICE_REGISTER(pbl_haptics_sim, &pbl_haptics_sim.dev);
