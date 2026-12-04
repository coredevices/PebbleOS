# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(bootbit.c version.c)

if(CONFIG_BOOT_PBLBOOT)
  # PBLBOOT boots an image with its header ahead of the firmware
  function(pbl_app_image input output)
    add_custom_command(OUTPUT ${output}
      COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${PBL_GENERATE_PY} pblboot-header
              --input ${input} --output ${output} --offset ${CONFIG_FIRMWARE_OFFSET}
      DEPENDS ${input} ${PBL_GENERATE_PY}
      WORKING_DIRECTORY ${PBL_BASE} VERBATIM)
  endfunction()
endif()
