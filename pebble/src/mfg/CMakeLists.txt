# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(mfg_command.c)
pbl_library_sources_glob_ifdef(CONFIG_MFG_MODE mfg_mode/*.c)
