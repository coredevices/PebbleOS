/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/phone_call.h>
#include <pebble/services/phone_call_util.h>

PBL_WEAK void phone_call_service_put_event(const PebblePhoneEvent *event) {
  phone_call_util_destroy_caller(event->caller);
}
