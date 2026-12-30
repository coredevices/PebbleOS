# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(
  console.c
  frame.c
)
pbl_iterable_section(con_channels)
pbl_library_sources_ifdef(CONFIG_CONSOLE_IMAGING imaging.c)
if(CONFIG_CONSOLE_IMAGING)
  pbl_iterable_section(con_img_regs)
endif()
pbl_library_sources_ifdef(CONFIG_CONSOLE_STDOUT stdout.c)
pbl_library_sources_ifdef(CONFIG_SHELL shell.c)
