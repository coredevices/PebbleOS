/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <nimble/transport/hci_h4.h>

struct os_mbuf;

/**
 * @brief Allocators for what the controller sends, for the H4 state machine.
 *
 * The state machine takes a missing buffer as a framing error, so these wait for the host to free
 * one. The transport backpressures the controller meanwhile.
 *
 * A peer can make the host hold every ACL buffer, and the events that would free them come behind
 * the ACL data that waits. If none is freed in time, the data goes to a sink, to be dropped.
 */
extern const struct hci_h4_allocators nimble_hci__allocs_from_ll;

/** @brief Whether an ACL buffer is the sink, whose data is to be dropped. It must not be freed. */
bool nimble_hci__alloc_is_sink(const struct os_mbuf *om);

/** @brief Set the allocators up. Call once, before the controller sends anything. */
void nimble_hci__alloc_init(void);
