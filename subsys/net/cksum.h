/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

// The Internet checksum (RFC 1071), summed over pieces: every piece but the last has an even
// length, as headers and pseudo-headers do.

uint32_t pbl_net__cksum_add(uint32_t sum, const void *data, size_t len);

// The checksum to write in a header, or 0 over data whose checksum is right.
uint16_t pbl_net__cksum_finish(uint32_t sum);
