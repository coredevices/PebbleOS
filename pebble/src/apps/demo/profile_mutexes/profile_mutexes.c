/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/mutex.h>
#include <pbl/logging/logging.h>
#include <pbl/profiler/profiler.h>

#include <pebble/applib/app.h>
#include <pebble/graphics/ui/app_window_stack.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/graphics/ui/window_stack.h>
#include <profile_mutexes.h>

static Window *window;
static PBL_MUTEX_DEFINE(s_mutex);
static PBL_MUTEX_DEFINE(s_rmutex);

static void profile_mutexes(void) {
  PBL_LOG_DBG("INITIALIZING PROFILER FOR MUTEXES!");
  pbl_profiler_reset();
  pbl_profiler_start();

  for (int i = 0; i < 10000; i++) {
    pbl_mutex_lock(&s_mutex, PBL_FOREVER);
    pbl_mutex_unlock(&s_mutex);
  }

  for (int i = 0; i < 10000; i++) {
    pbl_mutex_lock(&s_rmutex, PBL_FOREVER);
  }
  for (int i = 0; i < 10000; i++) {
    pbl_mutex_unlock(&s_rmutex);
  }

  pbl_profiler_print_stats();
}

static void s_main(void) {
  window = window_create();
  app_window_stack_push(window, true /* Animated */);

  profile_mutexes();

  app_event_loop();
}

const PebbleProcessMd *profile_mutexes_get_app_info(void) {
  static const PebbleProcessMdSystem s_app_info = {
    .common.main_func = &s_main,
    .name = "Profile Mutexes"
  };
  return (const PebbleProcessMd *)&s_app_info;
}
