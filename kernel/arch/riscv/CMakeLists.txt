# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library_sources(arch.c)
pbl_library_sources_ifdef(CONFIG_RISCV_CLIC clic.c trap.S)
pbl_library_sources_ifdef(CONFIG_RISCV_PLIC plic.c trap_plic.S)
pbl_library_sources_ifndef(CONFIG_RISCV_ISA_EXT_A atomic.c)

pbl_include_directories(include)
pbl_add_subdirectory_ifdef(CONFIG_CPU_NORDIC_VPR vendor/nordic)
pbl_add_subdirectory_ifdef(CONFIG_CPU_QEMU_RV32 vendor/qemu)
pbl_linker_include_directories(linker)
pbl_iterable_section(irq_prio UNSORTED)
pbl_link_options(-Wl,--entry=arch_riscv_reset)
