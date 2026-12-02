# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

set(sources fatfs/source/ff.c)
if(CONFIG_FATFS_LFN)
  list(APPEND sources fatfs/source/ffunicode.c)
endif()
pbl_include_directories(include fatfs/source)
pbl_library_named(fatfs)
pbl_library_kind(stlib)
pbl_library_sources(${sources})
