/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
//! Chat's data source. The UI (chat_ui.c, Pebblegram's) speaks the Chat watchapp's AppMessage
//! protocol; this answers it. Chat lists and messages come from the chat db the phone keeps
//! fresh (::BlobDBIdChat), built into the same dictionaries the watchapp's phone side sent.
//! Everything that needs the phone (sending, editing, older history) goes to it as the same
//! dictionaries over the chat service, and its answers come back into the UI's inbox.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pebble/applib/app_message/app_message.h>
#include <pebble/applib/dict.h>

void chat_ds_init(void);
void chat_ds_deinit(void);

//! The chat the app was opened for, from a notification's "Open chat"; the UI opens it once the
//! chat list is in. Implemented by chat_ui.c.
bool chat_ui_open_chat(const char *chat_id);
// Whether the delivered list holds this chat.
bool chat_ui_lists_chat(const char *chat_id);
// Text for the open chat's message bar, sent with its arrow; "" for none.
void chat_ui_set_draft(const char *text);

//! Whether the app was opened for a chat; the UI then keeps the chat list hidden until it opens.
bool chat_ds_has_launch_hint(void);

// True while the phone is connected to take the app's commands.
bool chat_ds_phone_connected(void);

//! The chat picture size the UI draws (square, in pixels), or 0 when pictures are off.
//! Implemented by chat_ui.c.
int chat_ui_avatar_size(void);

//! Whether the UI already holds chat_id's picture. Implemented by chat_ui.c.
bool chat_ui_has_avatar(const char *chat_id);

//! Shows chat_id's saved picture; false if none is saved. Implemented by chat_ui.c.
bool chat_ui_load_cached_avatar(const char *chat_id);

//! Reads chat_id's saved picture, or its length when buf is NULL; negative if none.
int chat_ds_cached_avatar(const char *chat_id, uint8_t *buf, int len);

//! Saves a picture the phone sent, for chat_ds_cached_avatar.
void chat_ds_save_avatar(const char *chat_id, const uint8_t *data, int len);

AppMessageResult chat_am_open(uint32_t size_inbound, uint32_t size_outbound);
AppMessageResult chat_am_outbox_begin(DictionaryIterator **iterator);
AppMessageResult chat_am_outbox_send(void);
AppMessageInboxReceived chat_am_register_inbox_received(AppMessageInboxReceived cb);
AppMessageInboxDropped chat_am_register_inbox_dropped(AppMessageInboxDropped cb);
AppMessageOutboxSent chat_am_register_outbox_sent(AppMessageOutboxSent cb);
AppMessageOutboxFailed chat_am_register_outbox_failed(AppMessageOutboxFailed cb);

#define app_message_open(in, out)                  chat_am_open((in), (out))
#define app_message_outbox_begin(iter)             chat_am_outbox_begin(iter)
#define app_message_outbox_send()                  chat_am_outbox_send()
#define app_message_register_inbox_received(cb)    chat_am_register_inbox_received(cb)
#define app_message_register_inbox_dropped(cb)     chat_am_register_inbox_dropped(cb)
#define app_message_register_outbox_sent(cb)       chat_am_register_outbox_sent(cb)
#define app_message_register_outbox_failed(cb)     chat_am_register_outbox_failed(cb)
