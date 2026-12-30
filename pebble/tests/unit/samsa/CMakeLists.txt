# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_samsa_pbw
  MODULES pfs
  SOURCES
    pebble/apps/normal/samsa/samsa_pbw.c
    third_party/uzlib/uzlib/src/adler32.c
    third_party/uzlib/uzlib/src/crc32.c
    third_party/uzlib/uzlib/src/tinflate.c
  INCLUDES ${PBL_BASE}/pebble/apps/normal/samsa
  DEFINES CONFIG_SAMSA_LOG_LEVEL=0
)

pebble_unit_test(test_samsa_types
  MODULES gtypes
  SOURCES
    pebble/apps/normal/samsa/samsa_types.c
  INCLUDES
    ${PBL_BASE}/pebble/apps/normal/samsa
    ${PBL_BASE}/third_party/samsa/samsa/include
)
