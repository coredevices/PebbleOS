/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>

#include <pbl/kernel/work.h>

#include <pebble/core/events.h>

//! Work queue of the Main task, which also takes the events posted to it
extern struct pbl_workq main_workq;

//! Run @p callback with @p data on Main, after what was posted to Main before. May be called
//! from an ISR. @p data must stay valid until the callback runs.
void main_work_call(CallbackEventCallback callback, void *data);

//! Run @p fn on Main with a copy of the @p size bytes at @p data, freed once it returns.
//! Thread context only.
void main_work_call_copy(CallbackEventCallback fn, const void *data, size_t size);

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

//! Handles a packed struct button_event on Main, then notifies button_observers.
void launcher_handle_button(void *data);
