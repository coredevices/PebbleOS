/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once
#include <stddef.h>
#include <stdint.h>

#include <pebble/system/reboot_reason.h>

[[noreturn]] void trigger_fault(RebootReasonCode reason_code, uint32_t lr);

//! Log a failed assert, panic or fault of the current process and kill it. Runs privileged on the
//! process' task.
[[noreturn]] void trigger_process_fault(uint32_t stashed_lr);
