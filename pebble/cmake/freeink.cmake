# SPDX-FileCopyrightText: 2026 Justin Mitchell
# SPDX-License-Identifier: Apache-2.0

# The archive supplies C includes. Verify it before extracting anything.
if(FREEINK_SYSTEM_DIR)
  message(FATAL_ERROR "Choose either FREEINK_SYSTEM_ZIP or FREEINK_SYSTEM_DIR")
endif()
if(NOT CONFIG_PLATFORM_NAME MATCHES "^(flint|basalt|emery)$")
  message(FATAL_ERROR "No prebuilt FreeInk fonts for ${CONFIG_PLATFORM_NAME}")
endif()

set(freeink_kit "FreeInkType-Pebble-0.1.0")
set(freeink_sha256 "5c3ea66010fb643b054dbf3457d3c499030452b3321533261571cffd7e051255")
file(SHA256 "${FREEINK_SYSTEM_ZIP}" freeink_digest)
if(NOT freeink_digest STREQUAL freeink_sha256)
  message(FATAL_ERROR "SHA-256 mismatch for ${freeink_kit}.zip. Expected ${freeink_sha256}")
endif()

set(freeink_folder "${freeink_kit}/${CONFIG_PLATFORM_NAME}")
file(ARCHIVE_EXTRACT INPUT "${FREEINK_SYSTEM_ZIP}"
  DESTINATION "${PROJECT_BINARY_DIR}/freeink"
  PATTERNS "${freeink_folder}/*")
set(FREEINK_SYSTEM_DIR "${PROJECT_BINARY_DIR}/freeink/${freeink_folder}")
