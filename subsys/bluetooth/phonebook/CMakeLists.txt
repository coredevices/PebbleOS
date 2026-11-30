# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(phonebook.c store.c)
pbl_library_sources_ifdef(CONFIG_BT_PHONEBOOK_SHELL shell.c)
