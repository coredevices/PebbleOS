# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# What the firmware ships with besides its image: the system resource pack,
# the .pbz bundle and the emulator the SDK runs apps in.

# Called after pbl_resources().
function(pbl_bundle)
  set(bundle_py ${PBL_BASE}/pebble/tools/cmake/bundle.py)
  set(elf ${PROJECT_BINARY_DIR}/pebbleos.elf)
  set(bin ${PROJECT_BINARY_DIR}/pebbleos.bin)

  if(PBL_PBPACK)
    pbl_firmware_artifacts(${PBL_PBPACK} ${PBL_LAYOUTS})
    # Preloaded where the flash driver looks for it.
    pbl_emscripten_preload(${PBL_PBPACK} /system_resources.pbpack)
    pbl_qemu_spi_flash_add(system-resources-bank-0 ${PBL_PBPACK})
  endif()

  # Images that run from the native build have nothing to bundle.
  if(NOT PBL_LINKER_SCRIPT)
    return()
  endif()

  if(PBL_PBPACK)
    # Reported after the link so that it lands next to the linker's memory
    # usage table. The stamp only exists to order and re-trigger the step.
    set(sizes_stamp ${PROJECT_BINARY_DIR}/pebbleos.sizes)
    add_custom_command(
      OUTPUT ${sizes_stamp}
      COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${bundle_py} size-resources
              --config ${PBL_DOTCONFIG} --pbpack ${PBL_PBPACK}
      COMMAND ${CMAKE_COMMAND} -E touch ${sizes_stamp}
      DEPENDS pebbleos ${PBL_PBPACK} ${bundle_py}
      WORKING_DIRECTORY ${PBL_BASE}
      COMMENT "Checking resource size"
      VERBATIM
    )
    pbl_firmware_artifacts(${sizes_stamp})
  endif()

  set(bundle_args --config ${PBL_DOTCONFIG} --firmware ${bin}
                  --board ${PBL_BOARD_NORMALIZED} --outdir ${PROJECT_BINARY_DIR})
  if(PBL_PBPACK)
    list(APPEND bundle_args --resources ${PBL_PBPACK} --layouts ${PBL_LAYOUTS})
  endif()
  if(CONFIG_MODDABLE_XIP)
    list(APPEND bundle_args --elf ${elf})
  endif()
  if(CONFIG_LOG_HASHED)
    list(APPEND bundle_args --loghash ${PBL_LOG_DICT})
  endif()
  add_custom_target(bundle
    COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${bundle_py} bundle ${bundle_args}
    DEPENDS pbl_firmware
    WORKING_DIRECTORY ${PBL_BASE}
    COMMENT "Bundling firmware"
    VERBATIM
  )

  # What the SDK emulates the platform with, next to its headers.
  if(CONFIG_SOC_QEMU_PEBBLE AND PBL_PBPACK)
    set(sdk_emu_extra "")
    if(CONFIG_MODDABLE_XIP)
      set(sdk_emu_extra --bin ${bin})
    endif()
    add_custom_target(sdk_emulator
      COMMAND ${PYTHON_EXECUTABLE} ${PBL_BASE}/pebble/tools/cmake/sdk_emulator.py
              --platform ${PBL_PLATFORM_NAME} --config ${PBL_DOTCONFIG}
              --elf ${elf} ${sdk_emu_extra}
              --spi-flash ${PROJECT_BINARY_DIR}/qemu_spi_flash.bin
              --layouts ${PBL_LAYOUTS}
              --output ${PROJECT_BINARY_DIR}/sdk/${PBL_PLATFORM_NAME}/qemu
      DEPENDS qemu_image_spi
      COMMENT "Packaging the emulator into ${PROJECT_BINARY_DIR}/sdk"
      VERBATIM
    )
  endif()
endfunction()
