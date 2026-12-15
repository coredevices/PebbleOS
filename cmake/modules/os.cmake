# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# PebbleOS itself: configures the build for a board and adds the kernel, the
# SoC, the drivers, the subsystems and the libraries, for the application
# cmake/PebbleOSConfig.cmake was found from, the firmware included.
#
# Included before the first project() call, with PBL_BASE and
# PBL_APPLICATION_SOURCE_DIR set. The image is linked once the
# application's CMakeLists.txt has been read to its end.

set(PBL_APPLICATION_SOURCE_DIR ${PBL_APPLICATION_SOURCE_DIR} CACHE INTERNAL
  "Source directory of the application")

set(BOARD "" CACHE STRING "Board to build for, e.g. asterix or obelix@pvt")
set(VARIANT "normal" CACHE STRING "Firmware variant: normal, prf or mfg")
set(ADDONS "" CACHE STRING "Add-ons plugged into the board, from boards/addons")
set_property(CACHE VARIANT PROPERTY STRINGS normal prf mfg)

if(NOT BOARD)
  message(FATAL_ERROR
    "No board selected. Configure with -DBOARD=<board>; the available "
    "boards are the directories under boards/.")
endif()
if(NOT VARIANT MATCHES "^(normal|prf|mfg)$")
  message(FATAL_ERROR "VARIANT must be 'normal', 'prf' or 'mfg', got '${VARIANT}'")
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(PYTHON_EXECUTABLE ${Python3_EXECUTABLE})

# The toolchain and the device tools come from the installed SDK.
include(pebbleos_sdk)

# Boards that do not run on ARM bring their own toolchain, and so can
# their cores and variants (BOARD[@REVISION][/CORE][/VARIANT]), the last one
# that has one winning.
string(REGEX REPLACE "[@/].*$" "" board_name "${BOARD}")
# A board is PebbleOS's, or one another repository of the workspace brings
execute_process(
  COMMAND ${PYTHON_EXECUTABLE} ${PBL_BASE}/tools/boards.py dir ${board_name}
          --srcdir ${PBL_BASE} --appdir ${PBL_APPLICATION_SOURCE_DIR}
  OUTPUT_VARIABLE board_dir OUTPUT_STRIP_TRAILING_WHITESPACE)
string(REPLACE "/" ";" board_qualifiers "${BOARD}")
list(POP_FRONT board_qualifiers)
list(REVERSE board_qualifiers)
set(board_toolchain "")
foreach(qualifier ${board_qualifiers})
  if(NOT board_toolchain AND EXISTS ${board_dir}/toolchain.${qualifier}.cmake)
    set(board_toolchain ${board_dir}/toolchain.${qualifier}.cmake)
  endif()
endforeach()
if(NOT CMAKE_TOOLCHAIN_FILE)
  if(board_toolchain)
    set(CMAKE_TOOLCHAIN_FILE ${board_toolchain})
  elseif(EXISTS ${board_dir}/toolchain.cmake)
    set(CMAKE_TOOLCHAIN_FILE ${board_dir}/toolchain.cmake)
  else()
    set(CMAKE_TOOLCHAIN_FILE ${PBL_BASE}/cmake/toolchain/arm.cmake)
  endif()
endif()

# ccache, when it is around.
find_program(CCACHE ccache)
if(CCACHE)
  set(CMAKE_C_COMPILER_LAUNCHER ${CCACHE})
  set(CMAKE_ASM_COMPILER_LAUNCHER ${CCACHE})
endif()

project(pebbleos VERSION 1.0 LANGUAGES C ASM)

# Kconfig symbols given on the command line (-DCONFIG_FOO=y) are passed
# through to Kconfig as overrides.
set(CONFIG_OVERRIDES "")
get_cmake_property(cache_variables CACHE_VARIABLES)
foreach(var ${cache_variables})
  if(var MATCHES "^CONFIG_")
    list(APPEND CONFIG_OVERRIDES "${var}=${${var}}")
  endif()
endforeach()

include(kconfig)

# The modules the configuration selects, ahead of what builds from them
include(modules)
pbl_modules_require_selected()

# Build steps run the tools of the toolchain through CROSS_COMPILE, the
# firmware's, or the Arm one a build with another compiler needs, such as a
# native one generating the app SDK.
if(CONFIG_REQUIRES_ARM_TOOLCHAIN AND NOT CONFIG_ARCH_ARM)
  include(cross_compile)
  pbl_find_cross_compile(PBL_ARM_CROSS_COMPILE ${PBL_ARM_TUPLES})
  set(PBL_TOOLCHAIN_ENV ${CMAKE_COMMAND} -E env PBL_MODULES_DIR=${PBL_MODULES_DIR} CROSS_COMPILE=${PBL_ARM_CROSS_COMPILE})
else()
  set(PBL_TOOLCHAIN_ENV ${CMAKE_COMMAND} -E env PBL_MODULES_DIR=${PBL_MODULES_DIR} CROSS_COMPILE=${CROSS_COMPILE})
endif()
include(extensions)
include(platform)
include(compiler)
include(libc)
include(linker)
include(firmware)
include(images)
include(devicetree)
include(canopen)

message(STATUS "Board: ${PBL_BOARD}, variant: ${VARIANT}")
if(ADDONS)
  message(STATUS "Add-ons: ${ADDONS}")
endif()

pbl_init()
if(PBL_LIBC_DEFINITIONS)
  pbl_compile_definitions(${PBL_LIBC_DEFINITIONS})
endif()

# The generated headers every firmware library may include.
add_custom_target(pbl_generated_headers)
if(TARGET pbl_picolibc)
  add_dependencies(pbl_generated_headers pbl_picolibc)
endif()

# FIXME: remove include/pbl once all modules use the prefix
pbl_include_directories(${PBL_BASE}/include ${PBL_BASE}/include/pbl)
pbl_include_directories(${CMAKE_BINARY_DIR}/generated/include)

# Nothing is built from modules that are not what the build was configured from
add_dependencies(pbl_generated_headers pbl_modules)

# The firmware reports the version it was built from.
set(version_h ${CMAKE_BINARY_DIR}/generated/include/pbl/version.h)
add_custom_command(
  OUTPUT ${version_h} ${CMAKE_BINARY_DIR}/generated/version.stamp
  COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${PBL_BASE}/tools/cmake/generate.py version
          --template ${PBL_BASE}/include/pbl/version.h.in
          --output ${version_h}
  DEPENDS ${PBL_BASE}/include/pbl/version.h.in
  WORKING_DIRECTORY ${PBL_BASE}
  COMMENT "Checking the firmware version"
  VERBATIM
)
# The stamp is never written, so the version is re-checked on every build;
# the header itself is only rewritten when it actually changes.
add_custom_target(pbl_version DEPENDS ${version_h})
add_dependencies(pbl_generated_headers pbl_version)

# An application outside this tree has its own build directories, so every
# directory here is given the one it has in a firmware build.
foreach(dir modules lib kernel soc subsys drivers boards)
  add_subdirectory(${PBL_BASE}/${dir} ${CMAKE_BINARY_DIR}/${dir})
endforeach()

cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL pbl_link_firmware)
