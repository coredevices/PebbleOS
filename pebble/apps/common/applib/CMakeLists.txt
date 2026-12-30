# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# The graphics code ships one implementation per screen colour depth.
if(CONFIG_SCREEN_COLOR_DEPTH_BITS EQUAL 1)
  set(excl 8_bit/**)
else()
  set(excl 1_bit/**)
endif()

if(NOT CONFIG_APP_INSTALL)
  list(APPEND excl
    voice
  )
endif()

if(NOT CONFIG_MIC)
  list(APPEND excl voice/voice_window.c)
endif()

list(APPEND excl
  compass_service.c
  compass_service_stub.c
  touch_service.c
  touch_service_stub.c
)

file(GLOB_RECURSE sources CONFIGURE_DEPENDS *.c)
pbl_filter_sources(sources EXCLUDE ${excl})

pbl_library()
pbl_library_sources(${sources})
pbl_library_sources_ifdef(CONFIG_SENSOR_MAG compass_service.c)
pbl_library_sources_ifndef(CONFIG_SENSOR_MAG compass_service_stub.c)
pbl_library_sources_ifdef(CONFIG_TOUCH touch_service.c)
pbl_library_sources_ifndef(CONFIG_TOUCH touch_service_stub.c)
pbl_library_sources_ifdef(CONFIG_MODDABLE_XIP moddable/xip_load.S)
