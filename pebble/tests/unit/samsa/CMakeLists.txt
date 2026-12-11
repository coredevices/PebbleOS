# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_samsa_pbw
  MODULES pfs
  SOURCES
    pebble/src/samsa/samsa_pbw.c
    ${PBL_MODULES_DIR}/uzlib/src/adler32.c
    ${PBL_MODULES_DIR}/uzlib/src/crc32.c
    ${PBL_MODULES_DIR}/uzlib/src/tinflate.c
  INCLUDES ${PBL_BASE}/pebble/src/samsa
  DEFINES CONFIG_SAMSA_LOG_LEVEL=0
)

pebble_unit_test(test_samsa_types
  MODULES gtypes
  SOURCES
    pebble/src/samsa/samsa_types.c
  INCLUDES
    ${PBL_BASE}/pebble/src/samsa
    ${PBL_MODULES_DIR}/samsa/include
)
