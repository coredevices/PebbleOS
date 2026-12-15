# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# The unit test build.
#
# Every test is a standalone executable: the test runner, the test file,
# and the handful of sources it exercises, compiled against the fakes and
# stubs of its test root. Tests declare themselves with pbl_unit_test();
# nothing is built until pbl_test_finalize() runs, so a source needed by
# several tests with the same compile flags is compiled once and shared.
#
# A test root is a directory of tests, tests/unit/ being the first. Another
# root's CMakeLists.txt extends what its tests see, then adds its
# directories of tests; what it sets stays in its directory scope:
#
#   PBL_TEST_INCLUDES_HEAD/TAIL  header directories
#   PBL_TEST_DEFINES             preprocessor defines
#   PBL_TEST_STUB_DIRS           directories of weak default stubs
#   PBL_TEST_OVERRIDE_DIRS       where OVERRIDES directories are looked up
#   PBL_TEST_FIXTURE_DIR         PBL_TEST_FIXTURE_PATH
#   PBL_TEST_OPTIONS             extra flags pbl_unit_test() takes; each
#                                <OPTION> brings PBL_TEST_OPTION_<OPTION>_
#                                DEFINES, _DEPENDS, _LINK_DEPENDS and
#                                _FIXTURES

define_property(GLOBAL PROPERTY PBL_TESTS
  BRIEF_DOCS "Registered tests, materialized by pbl_test_finalize()")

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
set(PBL_TEST_OPTIONS "")

# Set up the project: the compile options of the tests and the libraries
# they link, the sanitizers unless PBL_TEST_SANITIZE is off, and coverage
# when PBL_TEST_COVERAGE is set.
macro(pbl_test_init)
  set_property(GLOBAL PROPERTY PBL_TESTS "")
  set(PBL_TEST_OBJ_DIR ${CMAKE_BINARY_DIR}/objects CACHE INTERNAL "")

  enable_testing()
  pbl_init()

  # An error a sanitizer finds aborts the test. Misaligned accesses, which
  # packed structures make, are left alone, as in sanitized firmware builds,
  # and so are calls through cast function pointers, which callback and
  # property animation APIs rely on.
  if(PBL_TEST_SANITIZE)
    set(sanitize -fsanitize=address,undefined -fno-sanitize=alignment,function
                 -fsanitize-address-use-after-return=always -fno-sanitize-recover=all
                 -fno-omit-frame-pointer)
    list(APPEND PBL_TEST_C_FLAGS ${sanitize})
    add_link_options(${sanitize})
  endif()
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

  # The test roots, however PBL_TEST_ROOTS spells them
  set(PBL_TEST_ROOT_DIRS "")
  foreach(_pbl_test_root ${PBL_TEST_ROOTS})
    file(REAL_PATH ${_pbl_test_root} _pbl_test_root BASE_DIRECTORY ${PBL_BASE})
    list(APPEND PBL_TEST_ROOT_DIRS ${_pbl_test_root})
  endforeach()
endmacro()

# Add the test roots but the one being configured, the OS's, which adds its
# own tests.
function(pbl_test_add_roots)
  file(REAL_PATH ${CMAKE_CURRENT_SOURCE_DIR} self)
  foreach(root ${PBL_TEST_ROOT_DIRS})
    if(NOT root STREQUAL self)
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
#   SOURCES    as for pbl_unit_test()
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
#   SOURCES    the sources under test, relative to the repository root
#   SUBSTITUTIONS  NAME=VALUE pairs, @NAME@ in the paths of the sources
#              expanding to VALUE
#   DEFINES    extra preprocessor defines
#   INCLUDES   extra header directories
#   OVERRIDES  directories in the root's override directories that come
#              first on the header search path
#   LIBS       extra libraries to link
#   DEPENDS    targets that have to be built first, for a test that needs
#              a generated header
#   LABELS     ctest labels besides its directory
#   COMPILE_OPTIONS  extra compiler options
#   FUZZ       also build <name>_fuzz, which fuzzes the syscalls the sources
#              define, with the test's setup and teardown around each input
#              (see pbl_syscall_fuzz.h): as a test, on a fixed set of inputs,
#              or under libFuzzer with PBL_TEST_FUZZ
#
# and any of the root's PBL_TEST_OPTIONS.
function(pbl_unit_test name)
  cmake_parse_arguments(ARG "FUZZ;${PBL_TEST_OPTIONS}" "SOURCE"
    "MODULES;SOURCES;SUBSTITUTIONS;DEFINES;INCLUDES;OVERRIDES;LIBS;DEPENDS;LABELS;COMPILE_OPTIONS"
    ${ARGN})
  if(ARG_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "pbl_unit_test(${name}): unknown arguments ${ARG_UNPARSED_ARGUMENTS}")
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

  get_property(ids GLOBAL PROPERTY PBL_TESTS)
  if(name IN_LIST ids)
    message(FATAL_ERROR "pbl_unit_test(${name}): declared twice")
  endif()
  set_property(GLOBAL APPEND PROPERTY PBL_TESTS ${name})

  set(id ${name})
  set_property(GLOBAL PROPERTY PBL_TEST_${id}_DIR ${CMAKE_CURRENT_SOURCE_DIR})
  set_property(GLOBAL PROPERTY PBL_TEST_${id}_BINDIR ${CMAKE_CURRENT_BINARY_DIR})
  set_property(GLOBAL PROPERTY PBL_TEST_${id}_SOURCE ${ARG_SOURCE})
  set_property(GLOBAL PROPERTY PBL_TEST_${id}_FUZZ ${ARG_FUZZ})
  foreach(field MODULES SOURCES SUBSTITUTIONS DEFINES INCLUDES OVERRIDES LIBS DEPENDS LABELS
                COMPILE_OPTIONS)
    set_property(GLOBAL PROPERTY PBL_TEST_${id}_${field} "${ARG_${field}}")
  endforeach()

  # What the root gives its tests, as it stands where the test is declared.
  set(fixtures "")
  foreach(option ${PBL_TEST_OPTIONS})
    if(ARG_${option})
      set_property(GLOBAL APPEND PROPERTY PBL_TEST_${id}_DEFINES
        ${PBL_TEST_OPTION_${option}_DEFINES})
      set_property(GLOBAL APPEND PROPERTY PBL_TEST_${id}_DEPENDS
        ${PBL_TEST_OPTION_${option}_DEPENDS})
      set_property(GLOBAL APPEND PROPERTY PBL_TEST_${id}_LINK_DEPENDS
        ${PBL_TEST_OPTION_${option}_LINK_DEPENDS})
      list(APPEND fixtures ${PBL_TEST_OPTION_${option}_FIXTURES})
    endif()
  endforeach()
  set_property(GLOBAL PROPERTY PBL_TEST_${id}_FIXTURES "${fixtures}")
  set_property(GLOBAL PROPERTY PBL_TEST_${id}_ROOT_HEAD "${PBL_TEST_INCLUDES_HEAD}")
  set_property(GLOBAL PROPERTY PBL_TEST_${id}_ROOT_TAIL "${PBL_TEST_INCLUDES_TAIL}")
  set_property(GLOBAL PROPERTY PBL_TEST_${id}_ROOT_DEFINES
    "${PBL_TEST_DEFINES};PBL_TEST_FIXTURE_PATH=\"${PBL_BASE}/${PBL_TEST_FIXTURE_DIR}/\"")
  set_property(GLOBAL PROPERTY PBL_TEST_${id}_ROOT_STUBS "${PBL_TEST_STUB_DIRS}")
  set_property(GLOBAL PROPERTY PBL_TEST_${id}_ROOT_OVERRIDES "${PBL_TEST_OVERRIDE_DIRS}")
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
  set(fuzzers "")
  foreach(id ${ids})
    _pbl_test_add(${id})
    get_property(fuzz GLOBAL PROPERTY PBL_TEST_${id}_FUZZ)
    if(fuzz)
      list(APPEND fuzzers ${id})
    endif()
  endforeach()
  # The tests with a fuzzer, for the tools to find them
  list(JOIN fuzzers "\n" fuzzers)
  file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/fuzzers.txt CONTENT "${fuzzers}\n")
endfunction()

function(_pbl_test_add id)
  foreach(field DIR BINDIR SOURCE FUZZ MODULES SOURCES SUBSTITUTIONS DEFINES INCLUDES OVERRIDES LIBS
                DEPENDS LINK_DEPENDS LABELS COMPILE_OPTIONS FIXTURES ROOT_HEAD ROOT_TAIL ROOT_DEFINES
                ROOT_STUBS ROOT_OVERRIDES)
    get_property(${field} GLOBAL PROPERTY PBL_TEST_${id}_${field})
  endforeach()

  file(RELATIVE_PATH reldir ${PBL_BASE} ${DIR})
  set(test_dir ${BINDIR}/${id})

  # Header search path: overrides first, then the shared list and anything
  # the test asked for.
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
  foreach(dir ${ROOT_TAIL})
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

  set(defines ${ROOT_DEFINES} ${DEFINES} UNITTEST)

  set(options -Wno-unused-command-line-argument ${COMPILE_OPTIONS})

  _pbl_test_module_sources(module_sources ${id} ${MODULES})
  list(APPEND module_sources ${SOURCES})
  list(REMOVE_DUPLICATES module_sources)
  set(sources "")
  foreach(source ${module_sources})
    foreach(substitution ${SUBSTITUTIONS})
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
    list(APPEND sources ${source})
  endforeach()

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
  set(libs ${LIBS} ${stubs} libutil libcrc)

  _pbl_test_executable(${id} runme ${key} "${flags}" "${defines}" "${options}" "${sources}")

  if(FUZZ)
    # The same test, its syscalls registered for the fuzzer and its runner
    # the fuzzer's; the stubs define no syscalls and are shared.
    set(fuzz_options ${options})
    set(fuzz_defines ${defines} PBL_SYSCALL_FUZZ)
    if(PBL_TEST_FUZZ)
      list(APPEND fuzz_options -fsanitize=fuzzer-no-link)
      list(APPEND fuzz_defines PBL_TEST_LIBFUZZER)
    endif()
    set(fuzz_flags ${flags})
    if(PBL_TEST_FUZZ)
      list(APPEND fuzz_flags -fsanitize=fuzzer-no-link -DPBL_TEST_LIBFUZZER)
    endif()
    list(APPEND fuzz_flags -DPBL_SYSCALL_FUZZ)
    string(MD5 fuzz_key "${fuzz_flags};${ROOT_STUBS}")
    _pbl_test_executable(${id}_fuzz fuzz ${fuzz_key} "${fuzz_flags}" "${fuzz_defines}"
      "${fuzz_options}" "${sources};${PBL_BASE}/tests/unit/support/framework/pbl_syscall_fuzz.c")
    if(PBL_TEST_FUZZ)
      target_link_options(${id}_fuzz PRIVATE -fsanitize=fuzzer)
    endif()
  endif()

  if(PBL_TEST_FUZZ)
    return()
  endif()

  set(tests ${id})
  if(FUZZ)
    list(APPEND tests ${id}_fuzz)
  endif()
  foreach(test ${tests})
    add_test(NAME ${test} COMMAND $<TARGET_FILE:${test}> WORKING_DIRECTORY ${test_dir})
    set_tests_properties(${test} PROPERTIES LABELS "${reldir};${LABELS}")
    # Tests leave their fixtures allocated, so leaks are not checked.
    if(PBL_TEST_SANITIZE)
      set_tests_properties(${test} PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
    endif()
    if(FIXTURES)
      set_tests_properties(${test} PROPERTIES FIXTURES_REQUIRED "${FIXTURES}")
    endif()
  endforeach()
endfunction()

# The executable of a test: its sources, the fatal stubs and the runner
# compiled with flags under key, and the test's own file. Uses the
# caller's variables for the rest.
function(_pbl_test_executable target output key flags defines options sources)
  set(objects "")
  foreach(source ${sources})
    _pbl_test_object(object ${source} ${key} "${flags}")
    list(APPEND objects ${object})
  endforeach()
  # libutil calls util_assertion_failed() and has a weak copy of its own,
  # which a single-pass linker would pick over an archive already scanned.
  _pbl_test_object(object ${PBL_BASE}/tests/unit/support/stubs/default/fatal.c ${key} "${flags}")
  list(APPEND objects ${object})
  # The test runner, with main().
  _pbl_test_object(object ${PBL_BASE}/tests/unit/support/framework/pbl_test.c ${key} "${flags}")
  list(APPEND objects ${object})

  set_source_files_properties(${objects} PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
  add_executable(${target} ${SOURCE} ${objects})
  set_target_properties(${target} PROPERTIES
    OUTPUT_NAME ${output}
    RUNTIME_OUTPUT_DIRECTORY ${test_dir})
  target_include_directories(${target} PRIVATE ${head} ${rest})
  target_compile_options(${target} PRIVATE ${options})
  target_compile_definitions(${target} PRIVATE ${defines})
  target_link_libraries(${target} PRIVATE ${libs} m)
  if(DEPENDS)
    add_dependencies(${target} ${DEPENDS})
  endif()
  # Files the test needs to run but not to compile: only its link waits.
  if(LINK_DEPENDS)
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS ${LINK_DEPENDS})
  endif()
endfunction()
