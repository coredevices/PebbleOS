/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/reset_cause.h>

void debug_init(pbl_reset_cause_t reset_causes);

void debug_print_last_launched_app(void);
