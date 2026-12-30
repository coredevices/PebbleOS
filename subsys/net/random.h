/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

// Randomness for what an off-path attacker must not guess: identifiers, ports, sequence numbers.
// Without a random number generator the stack does not start, rather than run on guessable
// values.

// Draws the secret key of the keyed hash. Returns 0 or a negative errno.
int pbl_net__random_init(void);

// Returns 0 or a negative errno.
int pbl_net__random_u32(uint32_t *v);

// SipHash-2-4 of @p data with the secret key: the same for the same data until the next init.
uint64_t pbl_net__keyed_hash(const void *data, size_t len);

uint64_t pbl_net__siphash(const uint8_t key[16], const void *data, size_t len);
