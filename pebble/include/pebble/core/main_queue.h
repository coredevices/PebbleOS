/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pbl/kernel/work.h>

//! From a syscall of the current app or worker, call @p fn on Main after the process' earlier
//! calls. The syscall fails, killing the process, if its queue stays full.
void main_queue_call_from_process(pbl_work_call_fn_t fn, void *data);

//! Whether a call is queued.
bool main_queue_pending(void);

//! Submit @p work on @p q whenever a call is queued.
void main_queue_set_work(struct pbl_workq *q, struct pbl_work *work);
