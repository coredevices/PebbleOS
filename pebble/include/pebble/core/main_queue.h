/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pbl/kernel/work.h>

#include <pebble/core/pebble_tasks.h>

//! Queues of calls to run on Main: one for kernel tasks and interrupts, one for Main itself and
//! one for each process. Failing to queue a kernel call reboots.

void main_queue_init(void);

//! Call @p fn on Main. Also from an ISR.
void main_queue_call(pbl_work_call_fn_t fn, void *data);

//! Like main_queue_call(), but return false instead of waiting for room.
bool main_queue_try_call(pbl_work_call_fn_t fn, void *data);

//! Call @p fn on Main after the calls @p task queued so far.
void main_queue_call_after_process(PebbleTask task, pbl_work_call_fn_t fn, void *data);

//! From a syscall of the current app or worker, call @p fn on Main after the process' earlier
//! calls. The syscall fails, killing the process, if its queue stays full.
void main_queue_call_from_process(pbl_work_call_fn_t fn, void *data);

//! Drop the calls @p task queued.
void main_queue_reset_process(PebbleTask task);

//! Run the next queued call, without waiting. Return whether there was one.
bool main_queue_run_one(void);

//! Whether a call is queued.
bool main_queue_pending(void);

//! Submit @p work on @p q whenever a call is queued.
void main_queue_set_work(struct pbl_workq *q, struct pbl_work *work);
