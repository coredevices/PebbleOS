/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>
#include <string.h>

// These sizes represent the number of characters in the version
// strings and serial numbers. To store these, one additional byte is
// needed to store the null-terminator.
#define MFG_HW_VERSION_SIZE         9
#define MFG_SERIAL_NUMBER_SIZE      12
#define MFG_PCBA_SERIAL_NUMBER_SIZE 12

//! @return The last written final assembly serial number or "XXXXXXXXXXXX" if
//! no serial number has been written.
const char *mfg_get_serial_number(void);
const char *mfg_get_hw_version(void);
const char *mfg_get_pcba_serial_number(void);

typedef enum MfgSerialsResult {
  MfgSerialsResultSuccess,
  MfgSerialsResultFailIncorrectLength,
  MfgSerialsResultFailNoMoreSpace,
} MfgSerialsResult;

//! Writes the final assembly serial number to the flash OTP area, once.
//! @param serial The serial number (zero-terminated string) to be written
//! @param serial_size The length of the serial number, without the terminating zero. Must be
//! MFG_SERIAL_NUMBER_SIZE.
//! @return MfgSerialsResultSuccess if the write was successful,
//! MfgSerialsResultFailNoMoreSpace if a serial number was written already or the write failed,
//! or MfgSerialsResultFailIncorrectLength if serial_size is wrong.
MfgSerialsResult mfg_write_serial_number(const char *serial, size_t serial_size);

MfgSerialsResult mfg_write_pcba_serial_number(const char *serial, size_t serial_size);

MfgSerialsResult mfg_write_hw_version(const char *hwver, size_t hwver_size);
