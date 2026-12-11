# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# Modules: the repositories of the workspace's manifest, each checked out in
# a directory of its name under PBL_MODULES_DIR, by tools/modules.py. The
# workspace is the one the application is in, when it is in a repository of
# its own with a pbl.yml, and PebbleOS otherwise.

include_guard(GLOBAL)

set(PBL_MODULES_PY ${PBL_BASE}/tools/modules.py)

option(PBL_MODULES_ALLOW_CHANGES
  "Build from the modules as they are, when one holds changes or is not at its revision" OFF)

# The Kconfig step tells the workspace; without one, as for the unit tests,
# it is PebbleOS.
if(NOT PBL_WORKSPACE)
  set(PBL_WORKSPACE ${PBL_BASE})
endif()
set(PBL_MODULES_DIR ${PBL_WORKSPACE}/deps)

set(pbl_modules_command
  ${PYTHON_EXECUTABLE} ${PBL_MODULES_PY} --workspace ${PBL_WORKSPACE})
set(pbl_modules_options "")
if(PBL_MODULES_ALLOW_CHANGES)
  set(pbl_modules_options --allow-changes)
endif()

# A change of a manifest configures the build again
set_property(DIRECTORY ${CMAKE_SOURCE_DIR} APPEND PROPERTY
  CMAKE_CONFIGURE_DEPENDS ${PBL_BASE}/pbl.yml ${PBL_WORKSPACE}/pbl.yml)

# Have the named modules checked out at their revisions before going on,
# fetching the ones that are missing. A module holding changes stops the
# configuration, unless PBL_MODULES_ALLOW_CHANGES is on.
function(pbl_modules_require)
  if(NOT ARGN)
    return()
  endif()
  execute_process(
    COMMAND ${pbl_modules_command} update --build ${pbl_modules_options} ${ARGN}
    RESULT_VARIABLE ret)
  if(NOT ret EQUAL 0)
    message(FATAL_ERROR "The modules could not be checked out")
  endif()
endfunction()

# The modules the configuration selects, MODULE_<NAME> for module <name>, and
# the ones always fetched. They are checked again ahead of every build, which
# is from nothing else than what it was configured from.
function(pbl_modules_require_selected)
  execute_process(
    COMMAND ${pbl_modules_command} update --build ${pbl_modules_options}
            --config ${PBL_DOTCONFIG}
    RESULT_VARIABLE ret)
  if(NOT ret EQUAL 0)
    message(FATAL_ERROR "The modules could not be checked out")
  endif()
  add_custom_target(pbl_modules
    COMMAND ${pbl_modules_command} verify ${pbl_modules_options}
            --config ${PBL_DOTCONFIG}
    VERBATIM)
endfunction()
