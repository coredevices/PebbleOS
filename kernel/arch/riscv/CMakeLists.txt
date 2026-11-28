# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library_sources(
  arch.c
  trap.S
)
pbl_library_sources_ifdef(CONFIG_RISCV_CLIC clic.c)
if(NOT CONFIG_RISCV_ISA_EXT_A)
  pbl_library_sources(atomic.c)
endif()

pbl_include_directories(include)
pbl_add_subdirectory_ifdef(CONFIG_CPU_NORDIC_VPR vendor/nordic)
pbl_linker_include_directories(linker)
pbl_iterable_section(irq_prio UNSORTED)
pbl_link_options(-Wl,--entry=arch_riscv_reset)
