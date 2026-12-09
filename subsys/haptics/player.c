/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/haptics/player.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(haptics_player, CONFIG_HAPTICS_PLAYER_LOG_LEVEL);

//! Pulses standing in for the primitives an actuator does not have, in milliseconds.
static const uint8_t s_fallback_ms[PBL_HAPTICS_PRIMITIVE_COUNT] = {
  [PBL_HAPTICS_PRIMITIVE_TICK] = 20U,
  [PBL_HAPTICS_PRIMITIVE_CLICK] = 40U,
  [PBL_HAPTICS_PRIMITIVE_THUD] = 80U,
};

static bool prv_has_primitive(const struct pbl_haptics *haptics, uint8_t primitive) {
  return (pbl_haptics_get_props(haptics)->primitives & PBL_BIT(primitive)) != 0U;
}

//! Starts a step and returns the time it takes.
static uint32_t prv_start_step(struct pbl_haptics_player *player,
                               const struct pbl_haptics_step *step) {
  uint32_t duration_ms = step->duration_ms;
  int ret;

  switch (step->type) {
    case PBL_HAPTICS_STEP_TYPE_PRIMITIVE:
      if (prv_has_primitive(player->haptics, step->primitive)) {
        ret = pbl_haptics_play(player->haptics, step->primitive, step->amplitude, &duration_ms);
      } else {
        ret = pbl_haptics_on(player->haptics, step->amplitude);
        duration_ms = s_fallback_ms[step->primitive];
      }
      player->amplitude = step->amplitude;
      break;
    case PBL_HAPTICS_STEP_TYPE_ON:
      ret = pbl_haptics_on(player->haptics, step->amplitude);
      player->amplitude = step->amplitude;
      break;
    default:
      ret = pbl_haptics_off(player->haptics);
      player->amplitude = 0U;
      break;
  }

  if (ret != 0) {
    PBL_LOG_ERR("Step failed (%d)", ret);
  }

  return duration_ms;
}

//! Time to wait for a step ending @p duration_ms after the previous one, so that late callbacks
//! do not add up along the pattern.
static uint32_t prv_next_timeout_ms(struct pbl_haptics_player *player, uint32_t duration_ms) {
  const uint64_t elapsed_ms = pbl_uptime_ms() - player->start_ms;

  player->deadline_ms += duration_ms;
  if (player->deadline_ms <= elapsed_ms) {
    return 0U;
  }

  return (uint32_t)(player->deadline_ms - elapsed_ms);
}

static void prv_work(struct pbl_work *work) {
  struct pbl_delayed_work *dwork = PBL_CONTAINER_OF(work, struct pbl_delayed_work, work);
  struct pbl_haptics_player *player = PBL_CONTAINER_OF(dwork, struct pbl_haptics_player, work);
  uint8_t amplitude;
  bool changed;
  bool done = false;

  pbl_mutex_lock(&player->lock, PBL_FOREVER);

  if (!player->playing) {
    pbl_mutex_unlock(&player->lock);
    return;
  }

  amplitude = player->amplitude;

  if (player->next < player->count) {
    uint32_t duration_ms = prv_start_step(player, &player->steps[player->next]);

    player->next++;
    pbl_delayed_work_reschedule(&pbl_sys_workq_high, &player->work,
                                PBL_MSEC(prv_next_timeout_ms(player, duration_ms)));
  } else {
    (void)pbl_haptics_off(player->haptics);
    player->amplitude = 0U;
    player->playing = false;
    done = true;
  }

  changed = player->amplitude != amplitude;
  amplitude = player->amplitude;

  pbl_mutex_unlock(&player->lock);

  if (player->listener == nullptr) {
    return;
  }

  if (changed && player->listener->amplitude != nullptr) {
    player->listener->amplitude(player, amplitude);
  }

  if (done && player->listener->done != nullptr) {
    player->listener->done(player);
  }
}

static int prv_check_steps(const struct pbl_haptics_step *steps, size_t count) {
  for (size_t i = 0; i < count; i++) {
    const struct pbl_haptics_step *step = &steps[i];

    switch (step->type) {
      case PBL_HAPTICS_STEP_TYPE_PRIMITIVE:
        if (step->primitive >= PBL_HAPTICS_PRIMITIVE_COUNT || step->amplitude == 0U ||
            step->amplitude > PBL_HAPTICS_AMPLITUDE_MAX) {
          return -EINVAL;
        }
        break;
      case PBL_HAPTICS_STEP_TYPE_ON:
        if (step->amplitude > PBL_HAPTICS_AMPLITUDE_MAX) {
          return -EINVAL;
        }
        break;
      case PBL_HAPTICS_STEP_TYPE_PAUSE:
        break;
      default:
        return -EINVAL;
    }
  }

  return 0;
}

void pbl_haptics_player_init(struct pbl_haptics_player *player, const struct pbl_haptics *haptics,
                             const struct pbl_haptics_player_listener *listener) {
  *player = (struct pbl_haptics_player){
    .haptics = haptics,
    .listener = listener,
    .lock = PBL_MUTEX_INITIALIZER,
  };
  pbl_delayed_work_init(&player->work, prv_work);
}

int pbl_haptics_player_play(struct pbl_haptics_player *player, const struct pbl_haptics_step *steps,
                            size_t count) {
  int ret;

  ret = prv_check_steps(steps, count);
  if (ret != 0) {
    return ret;
  }

  pbl_mutex_lock(&player->lock, PBL_FOREVER);

  player->steps = steps;
  player->count = count;
  player->next = 0U;
  player->start_ms = pbl_uptime_ms();
  player->deadline_ms = 0U;
  player->playing = true;
  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &player->work, PBL_NO_WAIT);

  pbl_mutex_unlock(&player->lock);

  return 0;
}

void pbl_haptics_player_stop(struct pbl_haptics_player *player) {
  pbl_mutex_lock(&player->lock, PBL_FOREVER);
  player->playing = false;
  pbl_mutex_unlock(&player->lock);

  // A step that is running ends before the actuator is turned off
  pbl_delayed_work_cancel_sync(&player->work);

  pbl_mutex_lock(&player->lock, PBL_FOREVER);
  if (!player->playing) {
    (void)pbl_haptics_off(player->haptics);
    player->amplitude = 0U;
  }
  pbl_mutex_unlock(&player->lock);
}

bool pbl_haptics_player_is_playing(struct pbl_haptics_player *player) {
  bool playing;

  pbl_mutex_lock(&player->lock, PBL_FOREVER);
  playing = player->playing;
  pbl_mutex_unlock(&player->lock);

  return playing;
}
