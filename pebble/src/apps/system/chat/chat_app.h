/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

//! Whether the phone syncs chats (it wrote the chat db's meta record) or asked to open one.
bool chat_app_is_supported(void);

//! Forgets an Open chat the contact list (running at the time) couldn't take.
void chat_app_drop_launch_hint(void);

//! Runs the chat UI inside the Chat (send_text) app.
void chat_app_main(void);
