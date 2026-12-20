# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_add_subdirectory_ifdef(CONFIG_ARCH_ARM arm)
pbl_add_subdirectory_ifdef(CONFIG_ARCH_POSIX posix)
pbl_add_subdirectory_ifdef(CONFIG_ARCH_RISCV riscv)

pbl_library_sources_ifdef(CONFIG_ARCH_NEEDS_ATOMIC_CALLS atomic.c)
