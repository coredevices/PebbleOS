/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/tick_timer_service.h>
#include <pebble/observers/observers.h>

typedef struct TickTimerServiceState {
  TickHandler handler;
  TimeUnits tick_units;
  bool first_tick;
  bool last_is_24h;
  struct pbl_tm last_time;

  struct observer observer;
} TickTimerServiceState;

void tick_timer_service_state_init(TickTimerServiceState *state);

//! @internal
//! resets the Main task's tick timer handler
void tick_timer_service_init(void);

//! @internal
//! de-register the tick timer handler
void tick_timer_service_reset(void);
