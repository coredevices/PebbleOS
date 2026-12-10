# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# The unit test build.
#
# Every test is a standalone executable: the clar harness generated from
# the test file, the test itself, and the handful of sources it exercises,
# compiled against the fakes and stubs of its test root. Tests declare
# themselves with pbl_clar_test(); nothing is built until
# pbl_test_finalize() runs, so a source needed by several tests with the
# same compile flags is compiled once and shared.
#
# A test root is a directory of tests, tests/unit/ being the first. Another
# root's CMakeLists.txt extends what its tests see, then adds them with
# pbl_test_add_dirs(); what it sets stays in its directory scope:
#
#   PBL_TEST_INCLUDES_HEAD/TAIL  header directories
#   PBL_TEST_DEFINES             preprocessor defines
#   PBL_TEST_STUB_DIRS           directories of weak default stubs
#   PBL_TEST_OVERRIDE_DIRS       where OVERRIDES directories are looked up
#   PBL_TEST_FIXTURE_DIR         CLAR_FIXTURE_PATH
#   PBL_TEST_PLATFORMS           what PLATFORMS may name, 'default' first
#   PBL_TEST_PLATFORM_HOOK       function(<platform> <defines> <includes>
#                                <substitutions>) giving what a platform
#                                adds; substitutions are NAME=VALUE, for
#                                @NAME@ in SOURCES
#   PBL_TEST_OPTIONS             extra flags pbl_clar_test() takes; each
#                                <OPTION> brings PBL_TEST_OPTION_<OPTION>_
#                                DEFINES, _DEPENDS and _FIXTURES

define_property(GLOBAL PROPERTY PBL_TESTS
  BRIEF_DOCS "Registered clar tests, materialized by pbl_test_finalize()")

# The tests build for the host, at -O0 with symbols.
set(PBL_TEST_C_FLAGS
  -std=c23
  -Wall
  -Werror
  -g3
  -gdwarf-4
  -O0
  -fdata-sections
  -ffunction-sections
  -fno-common
  -ffp-contract=off
  -fexcess-precision=standard
)

# The context of a root, empty until one sets it: the OS root's
# CMakeLists.txt sets what every test sees.
set(PBL_TEST_INCLUDES_HEAD "")
set(PBL_TEST_INCLUDES_TAIL "")
set(PBL_TEST_DEFINES "")
set(PBL_TEST_STUB_DIRS "")
set(PBL_TEST_OVERRIDE_DIRS "")
set(PBL_TEST_FIXTURE_DIR "")
set(PBL_TEST_PLATFORMS default)
set(PBL_TEST_PLATFORM_HOOK "")
set(PBL_TEST_OPTIONS "")

# Add every directory under the current one that declares tests, except
# those matching <exclude>, a regular expression.
function(pbl_test_add_dirs)
  cmake_parse_arguments(ARG "" "EXCLUDE" "" ${ARGN})
  file(GLOB_RECURSE list_files CONFIGURE_DEPENDS
       RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} */CMakeLists.txt)
  list(SORT list_files)
  foreach(list_file ${list_files})
    get_filename_component(dir ${list_file} DIRECTORY)
    if(NOT ARG_EXCLUDE OR NOT dir MATCHES "${ARG_EXCLUDE}")
      add_subdirectory(${dir})
    endif()
  endforeach()
endfunction()

# Set up the project: the compile options of the tests and the libraries
# they link, and coverage when PBL_TEST_COVERAGE is set.
macro(pbl_test_init)
  set_property(GLOBAL PROPERTY PBL_TESTS "")
  set(PBL_TEST_OBJ_DIR ${CMAKE_BINARY_DIR}/objects CACHE INTERNAL "")

  enable_testing()
  pbl_init()

  if(PBL_TEST_COVERAGE)
    list(APPEND PBL_TEST_C_FLAGS -fprofile-arcs -ftest-coverage)
    add_link_options(--coverage)
  endif()
  add_compile_options(${PBL_TEST_C_FLAGS})

  # Apple's ARM64 linker uses chained fixups, which need pointer-aligned
  # relocations; packed structs with pointer members cannot supply them.
  if(APPLE)
    add_link_options(-Wl,-no_fixup_chains)
  endif()

  # The generated headers every library may include; the roots add theirs.
  add_custom_target(pbl_generated_headers)

  pbl_include_directories(${PBL_BASE}/include)
endmacro()

# Add the tests of the test roots <roots>, relative to the repository.
# The one being configured, the OS's, has its tests added from here and
# its support code left out; the others add their own.
function(pbl_test_add_roots)
  foreach(root ${ARGN})
    get_filename_component(root ${root} ABSOLUTE BASE_DIR ${PBL_BASE})
    if(root STREQUAL CMAKE_CURRENT_SOURCE_DIR)
      pbl_test_add_dirs(EXCLUDE "^support(/|$)")
    else()
      file(RELATIVE_PATH rel ${PBL_BASE} ${root})
      add_subdirectory(${root} ${CMAKE_BINARY_DIR}/${rel})
    endif()
  endforeach()
endfunction()

# Tests are named after their source file; a test that is not built at
# all is listed here rather than deleted, so it can be picked back up.
function(pbl_test_broken)
  set_property(GLOBAL APPEND PROPERTY PBL_TEST_BROKEN ${ARGN})
endfunction()

# Declare a named group of sources tests can pull in with MODULES.
#
#   SOURCES    as for pbl_clar_test()
#   REQUIRES   other modules whose sources come along
function(pbl_test_module name)
  cmake_parse_arguments(ARG "" "" "SOURCES;REQUIRES" ${ARGN})
  if(ARG_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "pbl_test_module(${name}): unknown arguments ${ARG_UNPARSED_ARGUMENTS}")
  endif()
  get_property(defined GLOBAL PROPERTY PBL_TEST_MODULE_${name} DEFINED)
  if(defined)
    message(FATAL_ERROR "pbl_test_module(${name}): declared twice")
  endif()
  define_property(GLOBAL PROPERTY PBL_TEST_MODULE_${name})
  set_property(GLOBAL PROPERTY PBL_TEST_MODULE_${name} "${ARG_SOURCES}")
  set_property(GLOBAL PROPERTY PBL_TEST_MODULE_${name}_REQUIRES "${ARG_REQUIRES}")
endfunction()

# The sources of <modules> and everything they require, dependencies first.
function(_pbl_test_module_sources out id)
  set(sources "")
  foreach(module ${ARGN})
    get_property(defined GLOBAL PROPERTY PBL_TEST_MODULE_${module} DEFINED)
    if(NOT defined)
      message(FATAL_ERROR "${id}: unknown module '${module}'")
    endif()
    get_property(requires GLOBAL PROPERTY PBL_TEST_MODULE_${module}_REQUIRES)
    _pbl_test_module_sources(required ${id} ${requires})
    get_property(own GLOBAL PROPERTY PBL_TEST_MODULE_${module})
    list(APPEND sources ${required} ${own})
  endforeach()
  list(REMOVE_DUPLICATES sources)
  set(${out} ${sources} PARENT_SCOPE)
endfunction()

# Declare a test. <name> names both the test and, unless SOURCE says
# otherwise, the file it is built from.
#
#   SOURCE     the test's own .c file
#   MODULES    groups of sources declared with pbl_test_module()
#   SOURCES    the sources under test, relative to the repository root;
#              @NAME@ expands to what the platform substitutes for it
#   PLATFORMS  which of the root's platforms to build it for (default:
#              'default')
#   DEFINES    extra preprocessor defines
#   INCLUDES   extra header directories
#   OVERRIDES  directories in the root's override directories that come
#              first on the header search path
#   LIBS       extra libraries to link
#   DEPENDS    targets that have to be built first, for a test that needs
#              a generated header
#
# and any of the root's PBL_TEST_OPTIONS.
function(pbl_clar_test name)
  cmake_parse_arguments(ARG "${PBL_TEST_OPTIONS}" "SOURCE"
    "MODULES;SOURCES;PLATFORMS;DEFINES;INCLUDES;OVERRIDES;LIBS;DEPENDS" ${ARGN})
  if(ARG_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "pbl_clar_test(${name}): unknown arguments ${ARG_UNPARSED_ARGUMENTS}")
  endif()

  get_property(broken GLOBAL PROPERTY PBL_TEST_BROKEN)
  if(name IN_LIST broken)
    return()
  endif()

  if(NOT ARG_SOURCE)
    set(ARG_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/${name}.c)
  elseif(NOT IS_ABSOLUTE ${ARG_SOURCE})
    set(ARG_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/${ARG_SOURCE})
  endif()
  if(NOT ARG_PLATFORMS)
    set(ARG_PLATFORMS default)
  endif()

  foreach(platform ${ARG_PLATFORMS})
    if(NOT platform IN_LIST PBL_TEST_PLATFORMS)
      message(FATAL_ERROR "pbl_clar_test(${name}): unknown platform '${platform}'")
    endif()
    if(platform STREQUAL "default")
      set(id ${name})
    else()
      set(id ${name}_${platform})
    endif()

    get_property(ids GLOBAL PROPERTY PBL_TESTS)
    if(id IN_LIST ids)
      message(FATAL_ERROR "pbl_clar_test(${name}): '${id}' declared twice")
    endif()
    set_property(GLOBAL APPEND PROPERTY PBL_TESTS ${id})

    set_property(GLOBAL PROPERTY PBL_TEST_${id}_NAME ${name})
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_PLATFORM ${platform})
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_DIR ${CMAKE_CURRENT_SOURCE_DIR})
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_BINDIR ${CMAKE_CURRENT_BINARY_DIR})
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_SOURCE ${ARG_SOURCE})
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_MODULES "${ARG_MODULES}")
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_SOURCES "${ARG_SOURCES}")
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_DEFINES "${ARG_DEFINES}")
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_INCLUDES "${ARG_INCLUDES}")
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_OVERRIDES "${ARG_OVERRIDES}")
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_LIBS "${ARG_LIBS}")
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_DEPENDS "${ARG_DEPENDS}")

    # What the root gives its tests, as it stands where the test is declared.
    set(fixtures "")
    foreach(option ${PBL_TEST_OPTIONS})
      if(ARG_${option})
        set_property(GLOBAL APPEND PROPERTY PBL_TEST_${id}_DEFINES
          ${PBL_TEST_OPTION_${option}_DEFINES})
        set_property(GLOBAL APPEND PROPERTY PBL_TEST_${id}_DEPENDS
          ${PBL_TEST_OPTION_${option}_DEPENDS})
        list(APPEND fixtures ${PBL_TEST_OPTION_${option}_FIXTURES})
      endif()
    endforeach()
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_FIXTURES "${fixtures}")
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_ROOT_HEAD "${PBL_TEST_INCLUDES_HEAD}")
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_ROOT_TAIL "${PBL_TEST_INCLUDES_TAIL}")
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_ROOT_DEFINES
      "${PBL_TEST_DEFINES};CLAR_FIXTURE_PATH=\"${PBL_BASE}/${PBL_TEST_FIXTURE_DIR}/\"")
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_ROOT_STUBS "${PBL_TEST_STUB_DIRS}")
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_ROOT_OVERRIDES "${PBL_TEST_OVERRIDE_DIRS}")
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_ROOT_HOOK "${PBL_TEST_PLATFORM_HOOK}")
  endforeach()
endfunction()

# Compile one firmware source with one set of flags, or hand back the
# object a previous test already had built with exactly those flags.
function(_pbl_test_object out source key flags)
  file(RELATIVE_PATH rel ${PBL_BASE} ${source})
  string(REPLACE "/" "__" flat ${rel})
  set(object ${PBL_TEST_OBJ_DIR}/${key}/${flat}.o)
  set(${out} ${object} PARENT_SCOPE)

  # One property per object: a lookup in an ever-growing list is quadratic.
  get_property(built GLOBAL PROPERTY PBL_TEST_OBJECT_${key}/${flat} SET)
  if(built)
    return()
  endif()
  set_property(GLOBAL PROPERTY PBL_TEST_OBJECT_${key}/${flat} 1)

  add_custom_command(
    OUTPUT ${object}
    COMMAND ${CMAKE_C_COMPILER_LAUNCHER} ${CMAKE_C_COMPILER} ${flags}
            -MD -MF ${object}.d -c ${source} -o ${object}
    DEPFILE ${object}.d
    DEPENDS ${source} pbl_generated_headers
    COMMENT "Building ${rel}"
    VERBATIM
  )
endfunction()

# Sources clar.py stitches into every generated harness.
file(GLOB _PBL_CLAR_TEMPLATES CONFIGURE_DEPENDS ${PBL_BASE}/tools/clar/*.c ${PBL_BASE}/tools/clar/clar.h)

# The default stubs, archived once per set of compile flags so that they
# see the same headers as the test. Every symbol in them must be weak, so
# that a test defining its own copy takes precedence. The assert stubs are
# linked as an object instead, see _pbl_test_add().
function(_pbl_test_stubs out key flags)
  set(lib pbl_test_stubs_${key})
  set(${out} ${lib} PARENT_SCOPE)
  if(TARGET ${lib})
    return()
  endif()

  set(sources "")
  foreach(dir ${ARGN})
    file(GLOB dir_sources CONFIGURE_DEPENDS ${PBL_BASE}/${dir}/*.c)
    list(APPEND sources ${dir_sources})
  endforeach()
  list(REMOVE_ITEM sources ${PBL_BASE}/tests/unit/support/stubs/default/fatal.c)
  set(objects "")
  foreach(source ${sources})
    _pbl_test_object(object ${source} ${key} "${flags}")
    list(APPEND objects ${object})
  endforeach()
  set_source_files_properties(${objects} PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
  add_library(${lib} STATIC ${objects})
  set_target_properties(${lib} PROPERTIES
    LINKER_LANGUAGE C
    ARCHIVE_OUTPUT_DIRECTORY ${PBL_TEST_OBJ_DIR}/${key})
endfunction()

function(pbl_test_finalize)
  get_property(ids GLOBAL PROPERTY PBL_TESTS)
  list(LENGTH ids count)
  message(STATUS "Unit tests: ${count}")

  file(MAKE_DIRECTORY ${PBL_TEST_OBJ_DIR})
  foreach(id ${ids})
    _pbl_test_add(${id})
  endforeach()
endfunction()

function(_pbl_test_add id)
  foreach(field NAME PLATFORM DIR BINDIR SOURCE MODULES SOURCES DEFINES INCLUDES OVERRIDES LIBS
                DEPENDS FIXTURES ROOT_HEAD ROOT_TAIL ROOT_DEFINES ROOT_STUBS ROOT_OVERRIDES
                ROOT_HOOK)
    get_property(${field} GLOBAL PROPERTY PBL_TEST_${id}_${field})
  endforeach()

  if(PLATFORM STREQUAL "default")
    set(binary runme)
  else()
    set(binary runme_${PLATFORM})
  endif()
  set(platform_defines "")
  set(platform_includes "")
  set(substitutions "")
  if(ROOT_HOOK)
    cmake_language(CALL ${ROOT_HOOK} ${PLATFORM}
                   platform_defines platform_includes substitutions)
  endif()

  file(RELATIVE_PATH reldir ${PBL_BASE} ${DIR})
  set(test_dir ${BINDIR}/${id})

  # Header search path: overrides first, then the shared list, with the
  # platform's resource headers and anything the test asked for.
  set(head "")
  foreach(dir ${ROOT_HEAD})
    list(APPEND head ${PBL_BASE}/${dir})
  endforeach()
  set(rest "")
  foreach(dir ${OVERRIDES})
    set(found "")
    foreach(base ${ROOT_OVERRIDES})
      if(NOT found AND IS_DIRECTORY ${PBL_BASE}/${base}/${dir})
        set(found ${PBL_BASE}/${base}/${dir})
      endif()
    endforeach()
    if(NOT found)
      message(FATAL_ERROR "${id}: override directory '${dir}' not found")
    endif()
    list(APPEND rest ${found})
  endforeach()
  foreach(dir ${ROOT_TAIL} ${platform_includes})
    if(IS_ABSOLUTE ${dir})
      list(APPEND rest ${dir})
    else()
      list(APPEND rest ${PBL_BASE}/${dir})
    endif()
  endforeach()
  foreach(dir ${INCLUDES})
    if(IS_ABSOLUTE ${dir})
      list(APPEND rest ${dir})
    else()
      list(APPEND rest ${PBL_BASE}/${dir})
    endif()
  endforeach()
  set(includes ${head} ${rest})

  set(defines ${ROOT_DEFINES} ${DEFINES} UNITTEST ${platform_defines})

  set(options -Wno-unused-command-line-argument)

  # Everything that changes the generated code, and nothing that does
  # not: two tests agreeing on all of it share their objects.
  set(flags ${PBL_TEST_C_FLAGS} ${options})
  # The objects are built outside of CMake's own rules, which pass the SDK
  # to compilers that do not find it themselves.
  if(CMAKE_OSX_SYSROOT)
    list(APPEND flags -isysroot ${CMAKE_OSX_SYSROOT})
  endif()
  foreach(define ${defines})
    list(APPEND flags -D${define})
  endforeach()
  foreach(dir ${includes})
    list(APPEND flags -I${dir})
  endforeach()
  string(MD5 key "${flags};${ROOT_STUBS}")

  _pbl_test_stubs(stubs ${key} "${flags}" ${ROOT_STUBS})

  _pbl_test_module_sources(module_sources ${id} ${MODULES})
  list(APPEND module_sources ${SOURCES})
  list(REMOVE_DUPLICATES module_sources)

  set(objects "")
  foreach(source ${module_sources})
    foreach(substitution ${substitutions})
      string(REGEX REPLACE "=.*" "" from "${substitution}")
      string(REGEX REPLACE "^[^=]*=" "" to "${substitution}")
      string(REPLACE "@${from}@" "${to}" source "${source}")
    endforeach()
    if(NOT IS_ABSOLUTE ${source})
      set(source ${PBL_BASE}/${source})
    endif()
    if(NOT EXISTS ${source})
      message(FATAL_ERROR "${id}: source ${source} not found")
    endif()
    _pbl_test_object(object ${source} ${key} "${flags}")
    list(APPEND objects ${object})
  endforeach()
  # libutil calls util_assertion_failed() and has a weak copy of its own,
  # which a single-pass linker would pick over an archive already scanned.
  _pbl_test_object(object ${PBL_BASE}/tests/unit/support/stubs/default/fatal.c ${key} "${flags}")
  list(APPEND objects ${object})

  # clar turns the test's suite functions into a main().
  add_custom_command(
    OUTPUT ${test_dir}/clar_main.c ${test_dir}/clar.h
    COMMAND ${PYTHON_EXECUTABLE} ${PBL_BASE}/tools/clar/clar.py
            --file=${SOURCE} --clar-path=${PBL_BASE}/tools/clar ${test_dir}
    DEPENDS ${SOURCE} ${PBL_BASE}/tools/clar/clar.py ${PBL_BASE}/tools/clar/_clar.py
            ${_PBL_CLAR_TEMPLATES}
    COMMENT "Generating clar harness for ${id}"
    VERBATIM
  )

  set_source_files_properties(${objects} PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
  add_executable(${id} ${SOURCE} ${test_dir}/clar_main.c ${objects})
  set_target_properties(${id} PROPERTIES
    OUTPUT_NAME ${binary}
    RUNTIME_OUTPUT_DIRECTORY ${test_dir})
  # clar.h lands next to the generated main.
  target_include_directories(${id} PRIVATE ${head} ${test_dir} ${rest})
  target_compile_options(${id} PRIVATE ${options})
  target_compile_definitions(${id} PRIVATE ${defines})
  # DUMA catches memory corruption; a handful of tests trip over it. It
  # has to come before any system library: it overrides malloc, and once
  # the linker has bound that to libc it stops looking.
  set(libs ${LIBS} ${stubs} libutil libcrc)
  if(NOT "DUMA_DISABLED" IN_LIST defines)
    list(APPEND libs duma pthread)
  endif()
  target_link_libraries(${id} PRIVATE ${libs} m)
  if(DEPENDS)
    add_dependencies(${id} ${DEPENDS})
  endif()

  add_test(NAME ${id} COMMAND $<TARGET_FILE:${id}> WORKING_DIRECTORY ${test_dir})
  set_tests_properties(${id} PROPERTIES LABELS "${reldir};${PLATFORM}")
  if(FIXTURES)
    set_tests_properties(${id} PROPERTIES FIXTURES_REQUIRED "${FIXTURES}")
  endif()
endfunction()
