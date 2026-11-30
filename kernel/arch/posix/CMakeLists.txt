# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library_sources(
  cycle.c
  mcu.c
)
pbl_library_sources_ifdef(CONFIG_ARCH_POSIX_FIBERS fiber.c)
pbl_library_sources_ifndef(CONFIG_ARCH_POSIX_FIBERS
  arch.c
  native.c
)

pbl_include_directories(include)
