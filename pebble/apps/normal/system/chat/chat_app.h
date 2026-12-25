/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <pebble/graphics/ui/window.h>

Window *chat_app_open(bool animated);
void chat_app_close(Window *window);
