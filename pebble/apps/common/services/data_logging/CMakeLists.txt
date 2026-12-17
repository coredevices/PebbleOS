# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

set(sources
  dls_endpoint.c
  dls_list.c
  dls_main.c
  dls_storage.c
  dls_syscalls.c
)
pbl_library()
pbl_library_sources(${sources})
pbl_library_sources_ifdef(CONFIG_ANALYTICS analytics.c)
pbl_library_sources_ifdef(CONFIG_SHELL shell.c)
