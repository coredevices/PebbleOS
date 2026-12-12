/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pbl/kernel/work.h>

//! Whether a call is queued.
bool main_queue_pending(void);

//! Submit @p work on @p q whenever a call is queued.
void main_queue_set_work(struct pbl_workq *q, struct pbl_work *work);
