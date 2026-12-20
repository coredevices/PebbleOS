# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_include_directories(include)

pbl_add_subdirectory_ifdef(CONFIG_SOC_DA1453X da1453x)

# The boot ROM loads the image after the header at the start of the SPI flash
if(CONFIG_SOC_DA1453X)
  function(pbl_soc_boot_image name partition)
    if(partition)
      message(FATAL_ERROR "DA1453X: the boot ROM only boots the application")
    endif()
    set(image ${PROJECT_BINARY_DIR}/pebbleos.bin)
    set(header ${PROJECT_BINARY_DIR}/boot_header.hex)
    math(EXPR address "${CONFIG_FLASH_BASE} + ${CONFIG_FLASH_OFFSET}" OUTPUT_FORMAT HEXADECIMAL)
    add_custom_command(OUTPUT ${header}
      COMMAND ${PYTHON_EXECUTABLE} ${PBL_BASE}/tools/cmake/da1453x_header.py
              --image ${image}
              --address ${address}
              --output ${header}
      DEPENDS ${image} ${PBL_BASE}/tools/cmake/da1453x_header.py
      COMMENT "Generating the boot header"
      VERBATIM)
    add_custom_target(pbl_boot_header ALL DEPENDS ${header})
    pbl_image_add_file(${name} ${header})
  endfunction()
endif()
