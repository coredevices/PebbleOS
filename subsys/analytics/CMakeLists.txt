# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(analytics.c metrics.c)
pbl_iterable_section(analytics)
pbl_iterable_section(analytics_m)
pbl_iterable_section(analytics_st UNSORTED)

# The heartbeat record, and its layout for the record parsers, read from the
# linked image.
if(PBL_LINKER_SCRIPT)
  pbl_linker_sources(bss record.ld)
  pbl_linker_sources(footer schema.ld)

  set(layout ${PROJECT_BINARY_DIR}/analytics.layout.json)
  add_custom_command(
    OUTPUT ${layout}
    COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${PBL_GENERATE_PY} analytics
            --elf ${PROJECT_BINARY_DIR}/pebbleos.elf --output ${layout}
    DEPENDS pebbleos ${PBL_GENERATE_PY}
    WORKING_DIRECTORY ${PBL_BASE}
    COMMENT "Generating the analytics record layout"
    VERBATIM
  )
  add_custom_target(pbl_analytics_layout ALL DEPENDS ${layout})
endif()
