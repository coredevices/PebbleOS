# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# Compiler and linker flags shared by every firmware object.

add_compile_options($<$<COMPILE_LANGUAGE:C>:-std=c23>)

add_compile_options(
  -Wall
  -Wextra
  -Wpointer-arith
  -Wno-unused-parameter
  -Wno-missing-field-initializers
)

if(CONFIG_COMPILER_WARNINGS_AS_ERRORS)
  add_compile_options(-Werror)
endif()

if(CONFIG_ARCH_POSIX)
  # Host clang does not know some of the GCC-only flags shared with ARM.
  add_compile_options(-Wno-unknown-warning-option)
  # Enums as small as the ARM EABI makes them, for the same struct layouts.
  set(pbl_arch_flags
    -fno-common
    -fno-strict-aliasing
    -fshort-enums
    -ffunction-sections
    -fdata-sections
  )
  set(pbl_sanitize_flags "")
  if(CONFIG_ASAN)
    list(APPEND pbl_sanitize_flags -fsanitize=address -fno-omit-frame-pointer)
    if(CONFIG_ASAN_RECOVER)
      list(APPEND pbl_sanitize_flags -fsanitize-recover=address)
    endif()
  endif()
  if(CONFIG_UBSAN)
    # Packed structs holding pointers leave what follows them misaligned on
    # a 64-bit host, which they are not on the target.
    list(APPEND pbl_sanitize_flags -fsanitize=undefined -fno-sanitize=alignment)
  endif()
  if(CONFIG_TSAN)
    list(APPEND pbl_sanitize_flags -fsanitize=thread)
  endif()
  # The host side is instrumented along with the firmware.
  list(APPEND pbl_arch_flags ${pbl_sanitize_flags})
  if(pbl_sanitize_flags)
    pbl_host_compile_options(${pbl_sanitize_flags})
  endif()
else()
  set(pbl_arch_flags
    -fvar-tracking-assignments
    -ffreestanding
    -ffunction-sections
    # let --gc-sections drop unreferenced const/data objects too
    -fdata-sections
    -fbuiltin
  )
endif()

if(CONFIG_DEBUG_INFO)
  # -gdwarf-4 is the more detailed debug info; -g3 additionally keeps the
  # macro definitions, which is a good deal slower to produce.
  if(CONFIG_DEBUG_INFO_MACROS)
    list(APPEND pbl_arch_flags -g3)
  else()
    list(APPEND pbl_arch_flags -g)
  endif()
  list(APPEND pbl_arch_flags -gdwarf-4)
endif()

if(CONFIG_COMPILER_SAVE_TEMPS)
  list(APPEND pbl_arch_flags -save-temps=obj)
endif()

if(CONFIG_CPU_CORTEX_M)
  list(APPEND pbl_arch_flags -mthumb)
endif()

if(CONFIG_ARCH_POSIX)
elseif(CONFIG_ARCH_RISCV)
  if(CONFIG_RISCV_ISA_RV32E)
    set(pbl_march rv32e)
    set(pbl_mabi ilp32e)
  else()
    set(pbl_march rv32i)
    set(pbl_mabi ilp32)
  endif()
  if(CONFIG_RISCV_ISA_EXT_M)
    string(APPEND pbl_march m)
  endif()
  if(CONFIG_RISCV_ISA_EXT_A)
    string(APPEND pbl_march a)
  endif()
  if(CONFIG_RISCV_ISA_EXT_C)
    string(APPEND pbl_march c)
  endif()
  string(APPEND pbl_march _zicsr_zifencei)
  # No gp-relative small data: the linker script has no small data sections.
  # Enums as small as the ARM EABI makes them, for the same struct layouts.
  list(APPEND pbl_arch_flags -march=${pbl_march} -mabi=${pbl_mabi} -mcmodel=medany
    -msmall-data-limit=0 -fshort-enums)
elseif(CONFIG_CPU_STAR_MC1)
  set(pbl_cpu star-mc1)
elseif(CONFIG_CPU_CORTEX_M33)
  set(pbl_cpu cortex-m33)
  if(NOT CONFIG_CPU_HAS_FPU)
    string(APPEND pbl_cpu +nofp)
  endif()
  if(NOT CONFIG_ARMV8_M_DSP)
    string(APPEND pbl_cpu +nodsp)
  endif()
elseif(CONFIG_CPU_CORTEX_M7)
  set(pbl_cpu cortex-m7)
elseif(CONFIG_CPU_CORTEX_M4)
  set(pbl_cpu cortex-m4)
endif()
if(pbl_cpu)
  list(APPEND pbl_arch_flags -mcpu=${pbl_cpu})
endif()

if(CONFIG_CPU_HAS_FPU)
  if(CONFIG_FP_SOFTFP_ABI)
    list(APPEND pbl_arch_flags -mfloat-abi=softfp)
  else()
    list(APPEND pbl_arch_flags -mfloat-abi=hard)
  endif()
  if(CONFIG_CPU_HAS_FPU_DOUBLE)
    list(APPEND pbl_arch_flags -mfpu=fpv5-d16)
  elseif(CONFIG_ARMV8_M_MAINLINE OR CONFIG_CPU_CORTEX_M7)
    list(APPEND pbl_arch_flags -mfpu=fpv5-sp-d16)
  else()
    list(APPEND pbl_arch_flags -mfpu=fpv4-sp-d16)
  endif()
endif()

# Reproducibility: strip the absolute source-root prefix from every
# embedded path, so binaries do not depend on where the tree sits.
# -ffile-prefix-map covers debug info and __FILE__; -fdebug-prefix-map is
# a subset, listed for toolchains predating -ffile-prefix-map.
list(APPEND pbl_arch_flags
  -ffile-prefix-map=${PBL_BASE}=.
  -fdebug-prefix-map=${PBL_BASE}=.
)

if(CONFIG_RELEASE)
  set(pbl_optimize -Os)
  message(STATUS "Optimization: release (-Os)")
elseif(CONFIG_NO_OPTIMIZATIONS)
  set(pbl_optimize -O0)
  message(STATUS "Optimization: none (-O0)")
elseif(CONFIG_DEBUG_OPTIMIZATIONS)
  set(pbl_optimize -Og)
  message(STATUS "Optimization: debug (-Og)")
else()
  set(pbl_optimize -Os)
  message(STATUS "Optimization: size (-Os)")
endif()

add_compile_options(${pbl_arch_flags} ${pbl_optimize})
if(CONFIG_ARCH_POSIX)
  add_link_options(${pbl_arch_flags} ${pbl_optimize})
else()
  add_link_options(-Wl,--warn-common ${pbl_arch_flags} ${pbl_optimize})
endif()

# Kconfig reaches every compilation unit, headers included.
# SHELL: keeps the flag and its argument together; CMake would
# otherwise fold the repeated -include options into one.
add_compile_options("SHELL:-include ${PBL_AUTOCONF_H}")
