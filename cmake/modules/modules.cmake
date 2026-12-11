# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# Modules: the repositories of the workspace's manifest, each checked out in
# a directory of its name under PBL_MODULES_DIR, by tools/modules.py. The
# workspace is the application's when it is in a repository of its own with
# a pbl.yml, and PebbleOS otherwise.

include_guard(GLOBAL)

set(PBL_MODULES_PY ${PBL_BASE}/tools/modules.py)

# The nearest pbl.yml at or above the application, if not PebbleOS's
set(PBL_WORKSPACE ${PBL_BASE})
if(PBL_APPLICATION_SOURCE_DIR)
  set(dir ${PBL_APPLICATION_SOURCE_DIR})
  while(NOT EXISTS ${dir}/pbl.yml)
    cmake_path(GET dir PARENT_PATH parent)
    if(parent STREQUAL dir)
      break()
    endif()
    set(dir ${parent})
  endwhile()
  if(EXISTS ${dir}/pbl.yml)
    set(PBL_WORKSPACE ${dir})
  endif()
endif()
set(PBL_MODULES_DIR ${PBL_WORKSPACE}/deps)

# A change of a manifest configures the build again
set_property(DIRECTORY ${CMAKE_SOURCE_DIR} APPEND PROPERTY
  CMAKE_CONFIGURE_DEPENDS ${PBL_BASE}/pbl.yml ${PBL_WORKSPACE}/pbl.yml)

# Have the named modules checked out at their revisions before going on,
# fetching the ones that are missing.
function(pbl_modules_require)
  if(NOT ARGN)
    return()
  endif()
  execute_process(
    COMMAND ${PYTHON_EXECUTABLE} ${PBL_MODULES_PY} --workspace ${PBL_WORKSPACE}
            update --build ${ARGN}
    RESULT_VARIABLE ret)
  if(NOT ret EQUAL 0)
    message(FATAL_ERROR "The modules could not be checked out")
  endif()
endfunction()

# The modules the configuration selects: MODULE_<NAME> for module <name>.
function(pbl_modules_require_selected)
  set(selected "")
  get_cmake_property(variables VARIABLES)
  foreach(variable ${variables})
    if(variable MATCHES "^CONFIG_MODULE_([A-Z0-9_]+)$" AND ${variable})
      string(TOLOWER ${CMAKE_MATCH_1} module)
      list(APPEND selected ${module})
    endif()
  endforeach()
  pbl_modules_require(${selected})
endfunction()
