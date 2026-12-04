# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_include_directories(include fatfs/source)
pbl_library_named(fatfs)
pbl_library_kind(stlib)
pbl_library_sources(fatfs/source/ff.c)
pbl_library_sources_ifdef(CONFIG_FATFS_LFN fatfs/source/ffunicode.c)
