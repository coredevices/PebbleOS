# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# The native SDK shims. The same generator produces the firmware side of
# the syscall boundary (pebble.auto.c) and the app side (libpebble.a plus
# the SDK headers), so the firmware build depends on it as well. The app
# side is the same for every platform of an ABI, and goes to build/sdk/<abi>.
# The `sdk` target rounds that out into a complete SDK with the description
# of the platform, the project templates, the shared tools and the waf app
# developers build with; see docs/sdk/building.md.

function(pbl_native_sdk)
  set(script ${PBL_BASE}/pebble/tools/generate_native_sdk/generate_pebble_native_sdk_files.py)
  set(symbols ${PBL_BASE}/pebble/tools/generate_native_sdk/exported_symbols.json)
  set(sdk_dir ${PROJECT_BINARY_DIR}/sdk/${CONFIG_PLATFORM_ABI})

  # The headers the generator parses, as listed in exported_symbols.json.
  file(READ ${symbols} symbols_json)
  string(JSON count LENGTH "${symbols_json}" files)
  math(EXPR last "${count} - 1")
  set(headers "")
  foreach(i RANGE ${last})
    string(JSON header GET "${symbols_json}" files ${i})
    list(APPEND headers ${PBL_BASE}/${header})
  endforeach()

  set(PBL_PEBBLE_AUTO_C ${PROJECT_BINARY_DIR}/pebble/pebble.auto.c)
  set(outputs
    ${PBL_PEBBLE_AUTO_C}
    ${PROJECT_BINARY_DIR}/pebble/pebble.auto.json
    ${sdk_dir}/include/pebble.h
    ${sdk_dir}/include/pebble_sdk_version.h
    ${sdk_dir}/include/pebble_process_info.h
    ${sdk_dir}/include/pebble_worker.h
    ${sdk_dir}/include/pebble_worker_sdk_version.h
    ${sdk_dir}/lib/libpebble.a
  )

  # A firmware that runs the apps itself has to be compiled as their ABI
  # needs, which the generator checks. One that interprets them need not.
  set(firmware_flags "")
  if(NOT CONFIG_SAMSA)
    # What every source is compiled with: the directory's options, after
    # the flags of the build as a whole and of its type. Not what a target
    # adds for itself.
    set(options "${CMAKE_C_FLAGS}")
    if(CMAKE_BUILD_TYPE)
      string(TOUPPER "${CMAKE_BUILD_TYPE}" build_type)
      string(APPEND options " ${CMAKE_C_FLAGS_${build_type}}")
    endif()
    separate_arguments(options NATIVE_COMMAND "${options}")
    get_directory_property(directory_options COMPILE_OPTIONS)
    list(APPEND options ${directory_options})
    list(FILTER options INCLUDE REGEX "^-(m[^$ ]*|f(no-)?short-enums)$")
    list(JOIN options " " options)
    set(firmware_flags "--firmware-flags=${options}")
  endif()

  add_custom_command(
    OUTPUT ${outputs}
    COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${script} --sdk-dir=${sdk_dir}
            --autoconf ${PROJECT_BINARY_DIR}/autoconf.h
            --abi ${CONFIG_PLATFORM_ABI} ${firmware_flags}
            ${symbols} ${PBL_BASE} ${PROJECT_BINARY_DIR}
            ${PBL_PLATFORM_NAME}
    DEPENDS ${script} ${symbols} ${headers}
            ${PBL_BASE}/pebble/tools/generate_native_sdk/generate_app_header.py
            ${PBL_BASE}/pebble/tools/generate_native_sdk/generate_app_shim.py
            ${PBL_BASE}/pebble/tools/pebble_sdk_platform.py
            ${PBL_BASE}/pebble/sdk/libpebble/entry.c
    WORKING_DIRECTORY ${PBL_BASE}
    COMMENT "Generating native SDK shims"
    VERBATIM
  )
  # The font keys apps may refer to, from the same whitelist.
  set(fonts_header ${sdk_dir}/include/pebble_fonts.h)
  add_custom_command(
    OUTPUT ${fonts_header}
    COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${PBL_BASE}/pebble/tools/cmake/generate.py sdk-fonts-header
            --input ${symbols} --output ${fonts_header}
            --platform ${PBL_PLATFORM_NAME}
    DEPENDS ${symbols} ${outputs}
    WORKING_DIRECTORY ${PBL_BASE}
    VERBATIM
  )

  add_custom_target(pbl_native_sdk DEPENDS ${outputs} ${fonts_header})

  # Packaging is asked for explicitly and copies a few hundred files, so it
  # repackages wholesale instead of tracking each one.
  add_custom_target(sdk
    COMMAND ${PYTHON_EXECUTABLE} ${PBL_BASE}/pebble/tools/cmake/sdk.py
            --output ${PROJECT_BINARY_DIR}/sdk --platform ${PBL_PLATFORM_NAME}
            --abi ${CONFIG_PLATFORM_ABI}
            --work-dir ${PROJECT_BINARY_DIR}/sdk-waf
    # What the app build knows the platform by.
    COMMAND ${PYTHON_EXECUTABLE} ${PBL_BASE}/pebble/tools/cmake/platform_config.py
            --dotconfig ${PBL_DOTCONFIG}
            --json ${PROJECT_BINARY_DIR}/sdk/${PBL_PLATFORM_NAME}/platform.json
    DEPENDS pbl_native_sdk
    COMMENT "Packaging the SDK into ${PROJECT_BINARY_DIR}/sdk"
    VERBATIM
  )

  set(PBL_SDK_DIR ${sdk_dir} PARENT_SCOPE)
  set(PBL_PEBBLE_AUTO_C ${PBL_PEBBLE_AUTO_C} PARENT_SCOPE)
endfunction()
