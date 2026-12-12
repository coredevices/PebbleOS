/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/reset_cause.h>

void debug_reboot_reason_print(pbl_reset_cause_t reset_causes);
