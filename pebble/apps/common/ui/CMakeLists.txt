# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

file(GLOB_RECURSE sources CONFIGURE_DEPENDS *.c)

# Windows and dialogs of installed apps
if(NOT CONFIG_APP_INSTALL)
  pbl_filter_sources(sources EXCLUDE
    dialogs/bt_conn_dialog.c
    dialogs/expandable_dialog.c
    option_menu_window.c
    progress_window.c
    selection_layer.c
    date_selection_window.c
    time_selection_window.c
    time_range_selection_window.c
    day_picker.c
  )
endif()

pbl_library()
pbl_library_sources(${sources})
