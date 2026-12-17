# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

set(dirs
  applib
  apps/core
  core
  debug
  popups
  process_management
  process_state
  resource
  services
  shell
  system
  ui
)
foreach(dir ${dirs})
  add_subdirectory(${dir} ${pebble_bin}/${dir})
endforeach()
