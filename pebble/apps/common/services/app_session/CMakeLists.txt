# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(app_session.c app_session_syscalls.c send.c)
pbl_library_sources_ifdef(CONFIG_APP_INSTALL capabilities.c)
