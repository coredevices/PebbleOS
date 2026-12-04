# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
file(GLOB sources CONFIGURE_DEPENDS *.c)
pbl_filter_sources(sources EXCLUDE resource_storage_file.c)
pbl_library_sources(${sources})
pbl_library_sources_ifndef(CONFIG_RECOVERY_FW resource_storage_file.c)
