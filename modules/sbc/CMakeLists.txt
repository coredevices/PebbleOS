# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

set(sbc_sources
  ${PBL_MODULES_DIR}/sbc/src/bits.c
  ${PBL_MODULES_DIR}/sbc/src/sbc.c
)

pbl_include_directories(${PBL_MODULES_DIR}/sbc/include)

pbl_library_named(sbc)
pbl_library_kind(stlib)
pbl_library_sources(${sbc_sources})
