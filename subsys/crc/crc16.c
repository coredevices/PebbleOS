/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/crc/crc.h>
#include <pbl/drivers/crc.h>

// Nybble-wide lookup table for polynomial 0x1021
static const uint16_t s_lut[16] = {
  0x0000, 0x1021, 0x2042, 0x3063, 0x4084, 0x50a5, 0x60c6, 0x70e7,
  0x8108, 0x9129, 0xa14a, 0xb16b, 0xc18c, 0xd1ad, 0xe1ce, 0xf1ef,
};

static uint16_t prv_crc16_xmodem_sw(uint16_t crc, const uint8_t *bytes, size_t len) {
  while (len--) {
    crc = (uint16_t)(crc << 4) ^ s_lut[((crc >> 12) ^ (*bytes >> 4)) & 0x0f];
    crc = (uint16_t)(crc << 4) ^ s_lut[((crc >> 12) ^ *bytes) & 0x0f];
    bytes++;
  }
  return crc;
}

uint16_t pbl_crc16_xmodem(uint16_t crc, const void *data, size_t len) {
  if (data == nullptr) {
    return crc;
  }

  const uint8_t *bytes = data;
#if defined(CONFIG_CRC_HW_ACCEL)
  if (len >= CONFIG_CRC_HW_MIN_LEN) {
    const size_t done = pbl_crc_crc16_xmodem(CRC, &crc, bytes, len);
    bytes += done;
    len -= done;
  }
#endif
  return prv_crc16_xmodem_sw(crc, bytes, len);
}
