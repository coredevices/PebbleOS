# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(language_pack.c protocol.c)
if(freeink_menus)
  pbl_library_sources(freeink_catalog.c)
endif()
