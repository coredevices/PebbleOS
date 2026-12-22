/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/uuid.h>

#include <pebble/api/app_worker.h>

//! @internal
//! Register the app message service with the event service system
void app_worker_message_init(void);
