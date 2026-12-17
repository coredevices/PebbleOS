# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
if(CONFIG_SHELL_SDK)
  pbl_library_sources_glob(RECURSE sdk/*.c)
else()
  pbl_library_sources_glob(RECURSE normal/*.c)
endif()
