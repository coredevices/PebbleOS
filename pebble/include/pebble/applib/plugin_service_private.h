/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/list.h>

#include <pebble/applib/plugin_service.h>

// We dynamically allocate one of these for every service we subscribe to
typedef struct {
  ListNode list_node;
  uint16_t service_index;       // index of the service
  PluginServiceHandler handler; // handler for this service
} PluginServiceEntry;

typedef struct PluginServiceState {
  ListNode subscribed_services; // Linked list of PluginServiceEntrys
} PluginServiceState;

void plugin_service_state_init(PluginServiceState *state);

//! Runs the handler of an event the kernel posted to this process
void plugin_service__received(void *token);
