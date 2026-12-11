# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

set(tinymt_sources ${PBL_MODULES_DIR}/tinymt/tinymt/tinymt32.c)
set(tinymt_includes ${PBL_MODULES_DIR}/tinymt/tinymt)
pbl_include_directories(${tinymt_includes})
pbl_library_named(tinymt32)
pbl_library_kind(stlib)
pbl_library_sources(${tinymt_sources})
