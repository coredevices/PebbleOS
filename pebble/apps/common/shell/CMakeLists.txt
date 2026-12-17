# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(prefs_syscalls.c system_theme.c system_theme_style.c)
pbl_library_sources_glob_ifdef(CONFIG_SHELL_MINIMAL minimal/*.c)
pbl_library_sources_glob_ifdef(CONFIG_SHELL_RECOVERY recovery/*.c)
