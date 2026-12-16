# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(bootbit.c version.c)

# The bootloader each watch boots the firmware with, flashed ahead of it
set(bootloader_asterix p2d-bootloader.hex)
set(bootloader_getafix pr2-bootloader.hex)
set(bootloader_obelix pt2-bootloader.hex)
set(bootloader_snowy pt-bootloader.hex)
if(NOT CONFIG_BOOT_NONE AND bootloader_${PBL_BOARD_NAME})
  pbl_image(bootloader
    HEX ${PBL_BASE}/third_party/bootloaders/pebbleos-bootloaders/${bootloader_${PBL_BOARD_NAME}}
    PARTITION bootloader)
endif()

if(CONFIG_BOOT_PBLBOOT)
  # PBLBOOT boots an image with its header ahead of the firmware
  function(pbl_app_image input output)
    add_custom_command(OUTPUT ${output}
      COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${PBL_BASE}/pebble/tools/cmake/generate.py pblboot-header
              --input ${input} --output ${output} --offset ${CONFIG_FIRMWARE_OFFSET}
      DEPENDS ${input} ${PBL_BASE}/pebble/tools/cmake/generate.py
      WORKING_DIRECTORY ${PBL_BASE} VERBATIM)
  endfunction()
endif()
