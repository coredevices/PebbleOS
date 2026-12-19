# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(esc.c)
pbl_library_sources_ifdef(CONFIG_ESC_LAN9252 lan9252.c)
pbl_library_sources_ifdef(CONFIG_ESC_POSIX posix/posix.c)
pbl_host_sources_ifdef(CONFIG_ESC_POSIX posix/posix_bottom.c)
