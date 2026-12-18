/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/build_id.h>
#include <pbl/util/build_id.h>

extern const ElfExternalNote TINTIN_BUILD_ID;

const uint8_t *pbl_build_id_get(size_t *len) {
  PBL_ASSERTN(TINTIN_BUILD_ID.data_length == (uint32_t)BUILD_ID_EXPECTED_LEN);

  if (len != nullptr) {
    *len = TINTIN_BUILD_ID.data_length;
  }

  return &TINTIN_BUILD_ID.data[TINTIN_BUILD_ID.name_length];
}
