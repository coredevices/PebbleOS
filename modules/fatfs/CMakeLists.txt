# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_include_directories(include ${PBL_MODULES_DIR}/fatfs/source)
pbl_library_named(fatfs)
pbl_library_kind(stlib)
pbl_library_sources(${PBL_MODULES_DIR}/fatfs/source/ff.c)
pbl_library_sources_ifdef(CONFIG_FATFS_LFN ${PBL_MODULES_DIR}/fatfs/source/ffunicode.c)
