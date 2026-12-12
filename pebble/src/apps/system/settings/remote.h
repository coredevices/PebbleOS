/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once
#include "bluetooth.h"

#include <pebble/core/events.h>

void settings_remote_menu_push(struct SettingsBluetoothData *bt_data, StoredRemote *stored_remote);
