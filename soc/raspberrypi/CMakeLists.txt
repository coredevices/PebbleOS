# SPDX-FileCopyrightText: 2026 Google LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_include_directories(include)

if(CONFIG_SOC_RP2350)
  add_subdirectory(rp2350)
endif()
