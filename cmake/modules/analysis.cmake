# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# Static analysis with cppcheck and clang-tidy, built on request only: it
# reads ninja's compilation database, so it needs the Ninja generator.

if(NOT CMAKE_GENERATOR MATCHES "Ninja")
  return()
endif()

set(pbl_analysis_dir ${PBL_BASE}/tools/analysis)
set(pbl_analyze_cmd ${PYTHON_EXECUTABLE} ${PBL_BASE}/tools/cmake/analyze.py
  --ninja ${CMAKE_MAKE_PROGRAM}
  --build-dir ${PROJECT_BINARY_DIR}
  --base ${PBL_BASE}
  --compiler ${CMAKE_C_COMPILER}
)

# Every source of the build, but third-party code.
add_custom_target(cppcheck
  COMMAND ${pbl_analyze_cmd}
          --scope . --exclude third_party
          --output-dir ${PROJECT_BINARY_DIR}/analysis/cppcheck
          --cppcheck --suppressions ${pbl_analysis_dir}/cppcheck.txt
  COMMENT "Analyzing the sources with cppcheck"
  USES_TERMINAL
  VERBATIM
)
add_custom_target(clang-tidy
  COMMAND ${pbl_analyze_cmd}
          --scope . --exclude third_party
          --output-dir ${PROJECT_BINARY_DIR}/analysis/clang-tidy
          --clang-tidy ${pbl_analysis_dir}/clang-tidy.yaml
  COMMENT "Analyzing the sources with clang-tidy"
  USES_TERMINAL
  VERBATIM
)
set(pbl_analysis_targets cppcheck clang-tidy)

# MISRA C applies to the kernel built for a device, not to the host build.
if(NOT CONFIG_ARCH_POSIX)
  add_custom_target(misra
    COMMAND ${pbl_analyze_cmd}
            --scope kernel --scope include/pbl/kernel
            # The atomics library of the compiler, with its names and signatures
            --exclude kernel/arch/riscv/atomic.c
            --output-dir ${PROJECT_BINARY_DIR}/analysis/misra
            --cppcheck --misra
            --suppressions ${pbl_analysis_dir}/cppcheck.txt
            --suppressions ${pbl_analysis_dir}/cppcheck-misra.txt
            --clang-tidy ${pbl_analysis_dir}/clang-tidy-misra.yaml
    COMMENT "Checking the kernel against MISRA C:2012"
    USES_TERMINAL
    VERBATIM
  )
  list(APPEND pbl_analysis_targets misra)
endif()

# Generated headers must exist; the firmware target is defined later.
foreach(target ${pbl_analysis_targets})
  add_dependencies(${target} pbl_firmware)
endforeach()
