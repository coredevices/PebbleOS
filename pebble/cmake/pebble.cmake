# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# What the Pebble applications share: the SDK platform they offer, the
# generators of their resources and bundle, and the code of pebble/apps/common
# and pebble/subsys. Included by an application's CMakeLists.txt after
# project().
#
# The code builds under pebble/ in the build directory, where the generators
# and the SDK tools expect what they generate.

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_LIST_DIR})

# The SDK platform the firmware offers apps: the one of Kconfig.platform its
# settings for the board pick. Tools are told it by name, and find what it
# is like in pebble/tools/pebble_sdk_platform.py.
set(PBL_PLATFORM_NAME ${CONFIG_PLATFORM_NAME})
message(STATUS "Platform: ${PBL_PLATFORM_NAME}")

# The oldest SDK whose apps run: 2.x apps are black and white, and
# rectangular.
if(CONFIG_PLATFORM_COLOR OR CONFIG_PLATFORM_ROUND)
  set(PBL_MIN_SDK_VERSION 3)
else()
  set(PBL_MIN_SDK_VERSION 2)
endif()

include(gettext)
include(nanopb)
include(resources)
include(bundle)

set(pebble_bin ${CMAKE_BINARY_DIR}/pebble)
file(MAKE_DIRECTORY ${pebble_bin})
pbl_include_directories(${PBL_BASE}/pebble/include ${PBL_BASE}/pebble/sdk/include ${pebble_bin})

add_subdirectory(${PBL_BASE}/pebble/apps/common ${pebble_bin}/common)
add_subdirectory(${PBL_BASE}/pebble/subsys ${pebble_bin}/subsys)

# The launcher's app registry, and the app id defines the sources use, from
# the application's list of system apps.
function(pebble_app_registry list)
  set(outdir ${pebble_bin}/shell)
  set(registry ${outdir}/system_app_registry_list.auto.h)
  set(app_ids ${outdir}/system_app_ids.auto.h)
  add_custom_command(
    OUTPUT ${registry} ${app_ids}
    COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${PBL_BASE}/pebble/tools/cmake/generate.py app-registry
            --input ${list}
            --registry ${registry} --enum ${app_ids}
            --config ${PBL_DOTCONFIG}
    DEPENDS ${list} ${PBL_DOTCONFIG}
    WORKING_DIRECTORY ${PBL_BASE}
    COMMENT "Generating the system app registry"
    VERBATIM
  )
  add_custom_target(pbl_app_registry DEPENDS ${registry} ${app_ids})
  add_dependencies(pbl_generated_headers pbl_app_registry)
endfunction()
