# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# The native SDK. The jump table in pebble/sdk/exports.tbl gives the
# firmware side of the syscall boundary (pebble.auto.c) and the app side
# (libpebble.a), next to the headers of pebble/sdk/include, so the firmware
# build depends on it as well. The app side is the same for every platform
# of an ABI, and goes to build/sdk/<abi>.
# The `sdk` target rounds that out into a complete SDK with the description
# of the platform, the project templates, the shared tools and the waf app
# developers build with; see docs/sdk/building.md.

function(pbl_native_sdk)
  set(tools ${PBL_BASE}/pebble/tools/generate_native_sdk)
  set(script ${tools}/generate_pebble_native_sdk_files.py)
  set(table ${PBL_BASE}/pebble/sdk/exports.tbl)
  set(sdk_dir ${PROJECT_BINARY_DIR}/sdk/${CONFIG_PLATFORM_ABI})

  file(GLOB_RECURSE headers CONFIGURE_DEPENDS ${PBL_BASE}/pebble/sdk/include/*.h
       ${PBL_BASE}/pebble/sdk/frozen/${PBL_PLATFORM_NAME}/include/*.h)
  file(GLOB tool_scripts CONFIGURE_DEPENDS ${tools}/*.py)

  set(PBL_PEBBLE_AUTO_C ${PROJECT_BINARY_DIR}/pebble/pebble.auto.c)
  set(outputs
    ${PBL_PEBBLE_AUTO_C}
    ${PROJECT_BINARY_DIR}/pebble/pebble.auto.json
    ${sdk_dir}/include/pebble.h
    ${sdk_dir}/include/pebble_fonts.h
    ${sdk_dir}/include/pebble_sdk_version.h
    ${sdk_dir}/include/pebble_process_info.h
    ${sdk_dir}/include/pebble_worker.h
    ${sdk_dir}/include/pebble_worker_sdk_version.h
    ${sdk_dir}/lib/libpebble.a
  )

  add_custom_command(
    OUTPUT ${outputs}
    COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${script} --sdk-dir=${sdk_dir}
            ${PBL_BASE} ${PROJECT_BINARY_DIR} ${PBL_PLATFORM_NAME}
    DEPENDS ${tool_scripts} ${table} ${headers}
            ${PBL_BASE}/pebble/include/pebble/process_management/pebble_process_info.h
            ${PBL_BASE}/pebble/include/pebble/graphics/draw/gcolor_definitions.h
            ${PBL_BASE}/pebble/apps/common/applib/pebble_warn_unsupported_functions.h
            ${PBL_BASE}/pebble/sdk/libpebble/entry.c
    WORKING_DIRECTORY ${PBL_BASE}
    COMMENT "Generating native SDK shims"
    VERBATIM
  )

  add_custom_target(pbl_native_sdk DEPENDS ${outputs})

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
