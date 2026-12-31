/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <pbl/wire/wire.h>

#include <pebble/services/chat_wire.h>

// Published when a reply, launch or connection change is available. Drain chat_take on each event.
PBL_WIRE_CHANNEL_DECLARE(chat_chan);
enum {
  ChatSendTimeoutMs = 40000
};

typedef struct {
  uint16_t id;
  uint8_t command, status;
  Uuid message;
  ChatBytes packet;
} ChatEvent;

// Open after subscribing. Close releases all outstanding requests. No request is retried.
bool chat_supported(void);
bool chat_connected(void);
void chat_start(void);
void chat_stop(void);
int chat_request(const ChatRequest *request);
void chat_cancel(uint16_t id);
// On success, the caller releases packet.data with pbl_free.
bool chat_take(ChatEvent *event);

// The shell installs a launch hook. Draft requests are acknowledged only once displayed.
void chat_register_launcher(bool (*launch)(void));
bool chat_launch_notification(const Uuid *chat, const ChatRequest *find);
void chat_ack_open(uint16_t id, bool shown);
