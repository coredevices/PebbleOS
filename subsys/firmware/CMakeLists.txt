# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library_named(firmware)
pbl_library_sources(firmware.c)

# The built-in blobs, embedded from the --embed-dir directories
string(REPLACE " " ";" builtin_names "${CONFIG_FIRMWARE_BUILTIN}")
list(REMOVE_ITEM builtin_names "")
set(blobs "")
set(entries "")
set(i 0)
foreach(name ${builtin_names})
  string(APPEND blobs "static const uint8_t s_blob${i}[] = {\n#embed \"${name}\"\n};\n\n")
  string(APPEND entries "  {.name = \"${name}\", .data = s_blob${i}, .size = sizeof(s_blob${i})},\n")
  math(EXPR i "${i} + 1")
endforeach()
if(i EQUAL 0)
  set(table "const struct pbl_firmware_builtin pbl_firmware_builtins[1];\n")
else()
  set(table "const struct pbl_firmware_builtin pbl_firmware_builtins[] = {\n${entries}};\n")
endif()
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/builtin.c CONTENT
  "#include <pbl/firmware/firmware.h>\n\n${blobs}${table}\nconst size_t pbl_firmware_num_builtins = ${i}U;\n")
pbl_library_sources(${CMAKE_CURRENT_BINARY_DIR}/builtin.c)
