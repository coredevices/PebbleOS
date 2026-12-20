# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library_sources(
  arch.c
  fault.c
  fpu.c
  irq.c
  reset.c
  vector_table.c
)
pbl_library_sources_ifdef(CONFIG_ARCH_HAS_DEBUGGER_DETECT debug.c)
pbl_library_sources_ifdef(CONFIG_COREDUMP coredump.c)
pbl_library_sources_ifdef(CONFIG_CPU_HAS_DCACHE dcache.c)
pbl_library_sources_ifdef(CONFIG_CPU_HAS_ICACHE icache.c)
pbl_library_sources_ifdef(CONFIG_USERSPACE syscall.c)
if(CONFIG_MPU)
  pbl_library_sources_ifdef(CONFIG_ARMV7_M mpu_armv7m.c)
  pbl_library_sources_ifdef(CONFIG_ARMV8_M_MAINLINE mpu_armv8m.c)
endif()

pbl_include_directories(include)
pbl_linker_include_directories(linker)
pbl_linker_sources(rom-start linker/exidx.ld)
pbl_iterable_section(irq_prio UNSORTED)

# Registers itself, so it cannot sit in the static library.
pbl_library_named(kernel__arch__arm__shell)
pbl_library_sources_ifdef(CONFIG_SHELL shell.c)
