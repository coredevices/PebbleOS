/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>

#include <pebble/process_management/app_manager.h>
#include <pebble/services/light.h>
#include <pebble/services/touch/touch_session.h>
#include <pebble/shell/prefs.h>
#include <pebble/ui/modals/modal_manager.h>

PBL_LOG_MODULE_DECLARE(service_touch, CONFIG_SERVICE_TOUCH_LOG_LEVEL);

//! The session lasts exactly as long as the backlight would stay on: arming
//! behaves as if the light had come on, even when ALS or DnD kept it dark.
//! Sampled per arm/extend so a pref change applies immediately.
static uint64_t prv_timeout_ticks(void) {
  return ((uint64_t)backlight_get_timeout_ms() * PBL_TICK_HZ) / 1000;
}

static uint64_t s_armed_until;

void touch_session_arm(TouchSessionArmSource source) {
  s_armed_until = pbl_uptime_ticks() + prv_timeout_ticks();
  PBL_LOG_DBG("Touch session armed (source %d)", (int)source);
}

void touch_session_extend(void) {
  if (touch_session_is_active()) {
    s_armed_until = pbl_uptime_ticks() + prv_timeout_ticks();
  }
}

bool touch_session_is_active(void) {
#ifdef CONFIG_SHELL_RECOVERY
  // The recovery shell has no touch navigation; keep the mfg touch test's
  // touch-follows-light behavior unconditional.
  return true;
#else
  if (pbl_uptime_ticks() < s_armed_until) {
    return true;
  }
  // Any UI the user deliberately entered is not guarded; only the idle
  // watchface needs arming.
  if (!app_manager_is_watchface_running()) {
    return true;
  }
  // A focused modal just demanded attention (notification, alarm): the
  // immediate touch response is intentional.
  if (modal_manager_get_enabled() && !(modal_manager_get_properties() & ModalProperty_Unfocused)) {
    return true;
  }
  // A lit backlight means something (button, shake, wake gesture) already
  // signalled engagement. One kept on by touch alone doesn't, or a stream of
  // false contacts would keep itself alive.
  return light_is_on() && !light_is_lit_by_touch();
#endif
}

void touch_session_reset(void) {
  s_armed_until = 0;
}
