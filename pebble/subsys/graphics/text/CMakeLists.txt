# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(
  perimeter.c
  layout.c
  render.c
  resources.c
)

if(freeink_manifest)
  pbl_library_sources(freeink.c freeink_system.c)
  set_source_files_properties(freeink_system.c PROPERTIES COMPILE_OPTIONS "-O2")
endif()
