# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# The firmware image: the final link, the hex/bin images derived from it,
# and the QEMU targets built on top.

set(PBL_FIRMWARE_PY ${PBL_BASE}/tools/cmake/firmware.py)
set(PBL_GENERATE_PY ${PBL_BASE}/tools/cmake/generate.py)

# The page a WebAssembly build is served in: SHELL, an Emscripten shell
# file, with FILES next to it. Without one, Emscripten's own page.
function(pbl_emscripten_page)
  cmake_parse_arguments(arg "" "SHELL" "FILES" ${ARGN})
  set_property(GLOBAL PROPERTY PBL_EMSCRIPTEN_SHELL ${arg_SHELL})
  set_property(GLOBAL PROPERTY PBL_EMSCRIPTEN_FILES ${arg_FILES})
endfunction()

# FILE is preloaded at PATH of a WebAssembly build's file system.
function(pbl_emscripten_preload file path)
  set_property(GLOBAL APPEND PROPERTY PBL_EMSCRIPTEN_PRELOAD ${file}@${path})
endfunction()

# FILES are built along with the firmware.
function(pbl_firmware_artifacts)
  set_property(GLOBAL APPEND PROPERTY PBL_FIRMWARE_ARTIFACTS ${ARGN})
endfunction()

# FILE is placed in flash partition PARTITION of the QEMU SPI flash image.
function(pbl_qemu_spi_flash_add partition file)
  set_property(GLOBAL APPEND PROPERTY PBL_QEMU_SPI_FLASH ${partition}=${file})
endfunction()

# Without the linker script, the image is a host executable: no images.
function(pbl_link_native)
  get_property(object_libs GLOBAL PROPERTY PBL_OBJECT_LIBS)
  get_property(static_libs GLOBAL PROPERTY PBL_STATIC_LIBS)

  add_executable(pebbleos ${PBL_RESOURCE_SOURCES} ${PBL_FIRMWARE_SOURCES})
  set_target_properties(pebbleos PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
  add_dependencies(pebbleos pbl_generated_headers)

  foreach(lib ${object_libs})
    target_sources(pebbleos PRIVATE $<TARGET_OBJECTS:${lib}>)
  endforeach()

  # The host side keeps none of the firmware's include paths and flags. It
  # builds as gnu23 rather than c23 to keep the POSIX APIs it talks to visible.
  get_property(host_sources GLOBAL PROPERTY PBL_HOST_SOURCES)
  get_property(host_includes GLOBAL PROPERTY PBL_HOST_INCLUDE_DIRS)
  get_property(host_options GLOBAL PROPERTY PBL_HOST_COMPILE_OPTIONS)
  add_library(pbl_host OBJECT ${host_sources})
  set_target_properties(pbl_host PROPERTIES
    INCLUDE_DIRECTORIES "${host_includes}"
    COMPILE_OPTIONS "-std=gnu23;-g;-Wall;-Wextra;-Wno-unused-parameter;${host_options}"
    COMPILE_DEFINITIONS ""
  )
  target_sources(pebbleos PRIVATE $<TARGET_OBJECTS:pbl_host>)

  if(APPLE OR EMSCRIPTEN)
    target_link_libraries(pebbleos PRIVATE pbl_interface ${static_libs} ${PBL_LIBC_LIBS})
  else()
    target_link_libraries(pebbleos PRIVATE pbl_interface
      -Wl,--start-group ${static_libs} ${PBL_LIBC_LIBS} -Wl,--end-group)
  endif()
  get_property(link_options GLOBAL PROPERTY PBL_LINK_OPTIONS)
  target_link_options(pebbleos PRIVATE ${link_options})
  # As on the target, code nothing calls is dropped, along with what only it
  # refers to.
  if(EMSCRIPTEN)
    # A page: kernel threads are fibers, which need Asyncify.
    set_target_properties(pebbleos PROPERTIES SUFFIX .html)
    target_link_options(pebbleos PRIVATE
      -sASYNCIFY
      -sASYNCIFY_STACK_SIZE=65536
      -sSTACK_SIZE=1048576
      -sINITIAL_MEMORY=134217728
      -sALLOW_MEMORY_GROWTH
    )
    get_property(preloads GLOBAL PROPERTY PBL_EMSCRIPTEN_PRELOAD)
    foreach(preload ${preloads})
      string(REGEX REPLACE "@[^@]*$" "" file ${preload})
      target_link_options(pebbleos PRIVATE --preload-file ${preload})
      set_property(TARGET pebbleos APPEND PROPERTY LINK_DEPENDS ${file})
    endforeach()
    get_property(shell GLOBAL PROPERTY PBL_EMSCRIPTEN_SHELL)
    if(shell)
      target_link_options(pebbleos PRIVATE --shell-file ${shell})
      set_property(TARGET pebbleos APPEND PROPERTY LINK_DEPENDS ${shell})
    endif()
    get_property(files GLOBAL PROPERTY PBL_EMSCRIPTEN_FILES)
    foreach(file ${files})
      cmake_path(GET file FILENAME name)
      configure_file(${file} ${PROJECT_BINARY_DIR}/${name} COPYONLY)
    endforeach()
  elseif(APPLE)
    # Packed structs hold pointers at unaligned offsets, which chained fixups
    # cannot rebase.
    target_link_options(pebbleos PRIVATE -Wl,-dead_strip -Wl,-no_fixup_chains)
  else()
    target_link_options(pebbleos PRIVATE -Wl,--gc-sections)
  endif()

  get_property(artifacts GLOBAL PROPERTY PBL_FIRMWARE_ARTIFACTS)
  add_custom_target(pbl_firmware ALL DEPENDS pebbleos ${artifacts})
endfunction()

function(pbl_link_firmware)
  if(NOT PBL_LINKER_SCRIPT)
    pbl_link_native()
    return()
  endif()

  get_property(object_libs GLOBAL PROPERTY PBL_OBJECT_LIBS)
  get_property(static_libs GLOBAL PROPERTY PBL_STATIC_LIBS)

  pbl_linker_script(ldscript ldscript_depends)

  add_executable(pebbleos ${PBL_RESOURCE_SOURCES} ${PBL_FIRMWARE_SOURCES})
  set_target_properties(pebbleos PROPERTIES
    OUTPUT_NAME pebbleos
    SUFFIX .elf
    RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
  )
  add_dependencies(pebbleos pbl_generated_headers)

  foreach(lib ${object_libs})
    target_sources(pebbleos PRIVATE $<TARGET_OBJECTS:${lib}>)
  endforeach()

  # A link group resolves the dependencies between the static libraries
  # without having to order them by hand.
  target_link_libraries(pebbleos PRIVATE
    pbl_interface
    -Wl,--start-group ${static_libs} ${PBL_LIBC_LIBS} -Wl,--end-group
  )

  # The map is tens of megabytes and costs about a fifth of the link, so
  # it is only written when something is going to read it.
  set(map_options "")
  if(CONFIG_LINKER_MAP)
    set(map_options -Wl,--cref -Wl,-Map=pebbleos.map)
  endif()

  target_link_options(pebbleos PRIVATE
    ${map_options}
    -Wl,--gc-sections
    # The QEMU gdb proxy reads this to walk the thread list.
    -Wl,--undefined=pbl_kernel_debug_layout
    -Wl,--build-id=sha1
    -Wl,--sort-section=alignment
    -Wl,--print-memory-usage
    ${PBL_LIBC_LINK_FLAGS}
    # Every allocation goes through the firmware's own heaps.
    -Wl,--wrap=malloc
    -Wl,--wrap=realloc
    -Wl,--wrap=calloc
    -Wl,--wrap=free
    -T${ldscript}
  )
  get_property(link_options GLOBAL PROPERTY PBL_LINK_OPTIONS)
  target_link_options(pebbleos PRIVATE ${link_options})
  if(NOT CONFIG_XIP)
    # Code and data share the RAM the image runs from
    target_link_options(pebbleos PRIVATE -Wl,--no-warn-rwx-segments)
  endif()
  set_property(TARGET pebbleos APPEND PROPERTY LINK_DEPENDS ${ldscript})
  add_custom_target(pbl_linker_script DEPENDS ${ldscript})
  add_dependencies(pebbleos pbl_linker_script)

  set(elf ${PROJECT_BINARY_DIR}/pebbleos.elf)
  if(CONFIG_MODDABLE_XIP)
    set_property(TARGET pebbleos APPEND PROPERTY LINK_DEPENDS
      ${PBL_FIRMWARE_PY} ${PBL_BASE}/tools/cmake/alloy.py ${PBL_BASE_PBPACK} ${PBL_RESOURCE_BALL})
    add_custom_command(TARGET pebbleos POST_BUILD
      COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${PBL_FIRMWARE_PY} stamp-alloy
              --input ${elf}
              --config ${PBL_DOTCONFIG}
              --resources ${PBL_BASE_PBPACK}
              --output-resources ${PBL_PBPACK}
              --resource-ball ${PBL_RESOURCE_BALL}
      BYPRODUCTS ${PBL_PBPACK}
      WORKING_DIRECTORY ${PBL_BASE}
      VERBATIM)
  endif()
  set(hex ${PROJECT_BINARY_DIR}/pebbleos.hex)
  set(bin ${PROJECT_BINARY_DIR}/pebbleos.bin)
  set(objcopy_args -S -R .stack -R .priv_bss -R .bss)
  if(CONFIG_MODDABLE_XIP)
    list(APPEND objcopy_args -R .alloy)
  endif()
  # An image that runs from RAM is stored in its flash partition
  set(hex_args "")
  if(NOT CONFIG_XIP)
    math(EXPR load_offset
      "${CONFIG_FLASH_BASE} + ${CONFIG_FLASH_OFFSET} + ${CONFIG_FIRMWARE_OFFSET} - ${CONFIG_SRAM_BASE}")
    set(hex_args --change-addresses=${load_offset})
  endif()

  if(COMMAND pbl_app_image)
    # The application makes the image it boots from the plain one
    set(raw_hex ${PROJECT_BINARY_DIR}/pebbleos.raw.hex)
    set(raw_bin ${PROJECT_BINARY_DIR}/pebbleos.raw.bin)
    add_custom_command(OUTPUT ${raw_hex}
      COMMAND ${CMAKE_OBJCOPY} ${objcopy_args} ${hex_args} -O ihex ${elf} ${raw_hex}
      DEPENDS pebbleos VERBATIM)
    add_custom_command(OUTPUT ${raw_bin}
      COMMAND ${CMAKE_OBJCOPY} ${objcopy_args} -O binary ${elf} ${raw_bin}
      DEPENDS pebbleos VERBATIM)
    pbl_app_image(${raw_hex} ${hex})
    pbl_app_image(${raw_bin} ${bin})
  else()
    add_custom_command(OUTPUT ${hex}
      COMMAND ${CMAKE_OBJCOPY} ${objcopy_args} ${hex_args} -O ihex ${elf} ${hex}
      DEPENDS pebbleos VERBATIM)
    add_custom_command(OUTPUT ${bin}
      COMMAND ${CMAKE_OBJCOPY} ${objcopy_args} -O binary ${elf} ${bin}
      DEPENDS pebbleos VERBATIM)
  endif()

  set(artifacts ${hex} ${bin})
  if(CONFIG_MODDABLE_XIP)
    set(alloy_bin ${PROJECT_BINARY_DIR}/alloy.bin)
    set(alloy_hex ${PROJECT_BINARY_DIR}/alloy.hex)
    add_custom_command(OUTPUT ${alloy_bin} ${alloy_hex}
      COMMAND ${CMAKE_OBJCOPY} -j .alloy -O binary ${elf} ${alloy_bin}
      COMMAND ${CMAKE_OBJCOPY} -j .alloy -O ihex ${elf} ${alloy_hex}
      DEPENDS pebbleos VERBATIM)
    list(APPEND artifacts ${alloy_bin} ${alloy_hex})
    pbl_qemu_spi_flash_add(alloy ${alloy_bin})
  endif()

  if(CONFIG_USERSPACE)
    set(syscalls_args --elf ${elf} --objdump ${CMAKE_OBJDUMP})
    set(syscalls_stamp ${PROJECT_BINARY_DIR}/pebbleos.syscalls)
    add_custom_command(
      OUTPUT ${syscalls_stamp}
      COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${PBL_FIRMWARE_PY} check-syscalls
              ${syscalls_args}
      COMMAND ${CMAKE_COMMAND} -E touch ${syscalls_stamp}
      DEPENDS pebbleos ${PBL_FIRMWARE_PY}
      WORKING_DIRECTORY ${PBL_BASE}
      COMMENT "Checking syscall definitions"
      VERBATIM
    )
    list(APPEND artifacts ${syscalls_stamp})
  endif()

  get_property(extra GLOBAL PROPERTY PBL_FIRMWARE_ARTIFACTS)
  list(APPEND artifacts ${extra})
  add_custom_target(pbl_firmware ALL DEPENDS ${artifacts})
  pbl_images(${hex})
  # So is the log dictionary, which the logging subsystem builds.
  if(TARGET pbl_log_dict)
    add_dependencies(pbl_firmware pbl_log_dict)
  endif()

  # The merged catalog is a target of its own, declared where its recipe is.
  get_property(pot GLOBAL PROPERTY PBL_POT_TARGET)
  if(pot)
    add_dependencies(pbl_firmware ${pot})
  endif()

  # --- Software bill of materials ----------------------------------------

  # Built on request only: it reads ninja's dependency logs, so it needs
  # the Ninja generator.
  if(CMAKE_GENERATOR MATCHES "Ninja")
    get_filename_component(toolchain_root ${CMAKE_C_COMPILER} DIRECTORY)
    get_filename_component(toolchain_root ${toolchain_root} DIRECTORY)
    execute_process(COMMAND ${CMAKE_C_COMPILER} -dumpmachine
      OUTPUT_VARIABLE toolchain_target OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
    add_custom_target(sbom
      COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${PBL_BASE}/tools/cmake/sbom.py generate
              --ninja ${CMAKE_MAKE_PROGRAM}
              --build-dir ${PROJECT_BINARY_DIR}
              --target pebbleos.elf
              --image ${bin}
              --board ${PBL_BOARD_NORMALIZED}
              --application ${PBL_APPLICATION_NAME}
              --toolchain-root ${toolchain_root}
              --toolchain-target ${toolchain_target}
              --compiler-version ${CMAKE_C_COMPILER_VERSION}
              --output ${PROJECT_BINARY_DIR}/pebbleos.cdx.json
      DEPENDS pbl_firmware
      WORKING_DIRECTORY ${PBL_BASE}
      COMMENT "Generating the software bill of materials"
      VERBATIM
    )
  endif()

  # --- Footprint reports --------------------------------------------------

  set(footprint_cmd ${PYTHON_EXECUTABLE} ${PBL_BASE}/tools/footprint/footprint.py
                    --elf ${elf} --base ${PBL_BASE})
  foreach(kind rom ram)
    string(TOUPPER ${kind} kind_upper)
    add_custom_target(${kind}_report
      COMMAND ${footprint_cmd} ${kind}
      DEPENDS pebbleos
      COMMENT "Reporting ${kind_upper} usage"
      USES_TERMINAL
      VERBATIM
    )
  endforeach()
  add_custom_target(footprint
    COMMAND ${footprint_cmd} all --output-dir ${PROJECT_BINARY_DIR}/footprint
            --title "${PBL_BOARD_NORMALIZED} ${PBL_APPLICATION_NAME}"
    DEPENDS pebbleos
    COMMENT "Writing the footprint reports"
    USES_TERMINAL
    VERBATIM
  )

  # --- QEMU flash images --------------------------------------------------

  if(CONFIG_SOC_QEMU_PEBBLE)
    add_custom_target(qemu_image_micro
      COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${PBL_FIRMWARE_PY} qemu-image-micro
              --input ${hex} --output ${PROJECT_BINARY_DIR}/qemu_micro_flash.bin
      DEPENDS pbl_firmware
      WORKING_DIRECTORY ${PBL_BASE}
      VERBATIM
    )
    set(spi_args --config ${PBL_DOTCONFIG} --output ${PROJECT_BINARY_DIR}/qemu_spi_flash.bin)
    get_property(spi_files GLOBAL PROPERTY PBL_QEMU_SPI_FLASH)
    foreach(spi_file ${spi_files})
      list(APPEND spi_args --place ${spi_file})
    endforeach()
    add_custom_target(qemu_image_spi
      COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${PBL_FIRMWARE_PY} qemu-image-spi ${spi_args}
      DEPENDS pbl_firmware
      WORKING_DIRECTORY ${PBL_BASE}
      VERBATIM
    )
    if(CONFIG_MODDABLE_XIP)
      set(qemu_alloy_args --config ${PBL_DOTCONFIG} --alloy ${alloy_bin}
                          --output ${PROJECT_BINARY_DIR}/qemu_spi_flash.bin)
      if(PBL_PBPACK)
        list(APPEND qemu_alloy_args --resources ${PBL_PBPACK})
      endif()
      add_custom_target(qemu_image_alloy
        COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${PBL_FIRMWARE_PY} qemu-image-alloy
                ${qemu_alloy_args}
        DEPENDS pbl_firmware
        WORKING_DIRECTORY ${PBL_BASE}
        VERBATIM
      )
    endif()
  endif()
endfunction()
