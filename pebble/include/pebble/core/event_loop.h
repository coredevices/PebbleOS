/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/kernel/work.h>

#include <pebble/core/events.h>

//! Work queue of the Main task, which also handles the events posted to it
extern struct pbl_workq main_workq;

//! Run @p fn with @p data on Main, after what was posted to Main before. Resets the system if
//! Main cannot take it in time.
void main_work_call(CallbackEventCallback fn, void *data);

//! Like main_work_call(), but returns false at once if Main has no room
bool main_work_try_call(CallbackEventCallback fn, void *data);

//! Handle an event posted to Main
void main_handle_event(PebbleEvent *e);

bool launcher_task_is_current_task(void);

//! Increment or decrement a reference count of services that want the launcher
//! to block pop-ups; used by getting started and firmware update
void launcher_block_popups(bool ignore);

//! Returns true if popups are currently being blocked
bool launcher_popups_are_blocked(void);

void launcher_main_loop(void);

//! Cancel the force quit timer that may currently be running if the back button
//! was pressed down.
void launcher_cancel_force_quit(void);
