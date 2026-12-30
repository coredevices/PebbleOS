/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/wire/wire.h>

#include <pebble/core/pebble_tasks.h>

//! Wire domains of Main, the app and the worker: subscribers run on their task,
//! in order with the other calls queued for it.

//! @return The wire domain of @p task, NULL if it has none.
struct pbl_wire_domain *pebble_task_wire_domain(PebbleTask task);

//! @return The task a wire domain serves, PebbleTask_Unknown if none.
PebbleTask pebble_task_for_wire_domain(const struct pbl_wire_domain *domain);
