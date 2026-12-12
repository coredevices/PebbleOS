# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

add_subdirectory(demo)
add_subdirectory(system)
pbl_add_subdirectory_ifdef(CONFIG_SHELL_SDK sdk)
pbl_add_subdirectory_ifndef(CONFIG_SHELL_SDK watch)
