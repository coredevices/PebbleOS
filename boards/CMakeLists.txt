# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_include_directories(.)
# A board the application brings is kept in its own boards directory
cmake_path(GET PBL_BOARD_DIR PARENT_PATH board_root)
if(NOT board_root STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  pbl_include_directories(${board_root})
endif()

pbl_library()
if(EXISTS ${PBL_BOARD_DIR}/${PBL_BOARD_NAME}.c)
  pbl_library_sources(${PBL_BOARD_DIR}/${PBL_BOARD_NAME}.c)
endif()
pbl_devicetree()
