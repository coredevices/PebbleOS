/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "cksum.h"

#include <pbl/util/byteorder.h>

uint32_t pbl_net__cksum_add(uint32_t sum, const void *data, size_t len) {
  const uint8_t *p = data;

  while (len >= 2U) {
    sum += pbl_get_be16(p);
    // Folding as it goes keeps the sum from overflowing on any length
    sum = (sum & 0xFFFFU) + (sum >> 16);
    p += 2;
    len -= 2U;
  }

  if (len != 0U) {
    sum += (uint32_t)p[0] << 8;
    sum = (sum & 0xFFFFU) + (sum >> 16);
  }

  return sum;
}

uint16_t pbl_net__cksum_finish(uint32_t sum) {
  while ((sum >> 16) != 0U) {
    sum = (sum & 0xFFFFU) + (sum >> 16);
  }

  return (uint16_t)~sum;
}
