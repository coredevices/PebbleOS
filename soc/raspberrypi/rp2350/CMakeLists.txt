# SPDX-FileCopyrightText: 2026 Google LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_include_directories(.)
pbl_library_sources(
  image_def.c
  init.c
)
pbl_linker_sources(rom-start rom_start.ld)
