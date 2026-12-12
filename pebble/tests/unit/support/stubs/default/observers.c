/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/observers/observers.h>

PBL_WEAK void observer_add(struct observer *observer) {
}

PBL_WEAK void observer_remove(struct observer *observer) {
}

PBL_WEAK void observers__dispatch(struct observers *observers, void *data) {
}

PBL_WEAK void observers_notify(struct observers *observers, void *data) {
}

PBL_WEAK void observers_clear_task(PebbleTask task) {
}
