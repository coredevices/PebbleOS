/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

/* The peer to go back to: the last one whose link was encrypted, kept in a settings file */

#define PEER_ADDR_LEN 6U

/* Keeps a peer as the last one, if it is not already. */
int pbl_bt_link__peer_set_last(const uint8_t *addr);

/*
 * Gives the peer to go back to: the last one, if the key store still has its link key, or else
 * the first one the store has a link key of. Returns whether there is one.
 */
bool pbl_bt_link__peer_choose(uint8_t *addr);
