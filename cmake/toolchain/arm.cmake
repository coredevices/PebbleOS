# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# Bare-metal Arm toolchain: the PebbleOS SDK's, or an external one, see
# cmake/modules/cross_compile.cmake. Architecture flags are not set here: they
# are derived from Kconfig by cmake/modules/compiler.cmake once the
# configuration is known.

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

include(${CMAKE_CURRENT_LIST_DIR}/../modules/cross_compile.cmake)

pbl_find_cross_compile(CROSS_COMPILE ${PBL_ARM_TUPLES})
pbl_cross_toolchain()
