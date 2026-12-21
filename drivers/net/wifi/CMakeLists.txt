# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(wifi.c regdom_db.c)
pbl_library_sources_ifdef(CONFIG_WIFI_AIC8800 aic8800.c)
pbl_library_sources_ifdef(CONFIG_WIFI_NL80211 nl80211/wifi_nl80211.c)
pbl_host_sources_ifdef(CONFIG_WIFI_NL80211 nl80211/wifi_nl80211_bottom.c)

if(CONFIG_WIFI_NL80211)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(LIBNL REQUIRED libnl-genl-3.0)
  pbl_host_compile_options(${LIBNL_CFLAGS})
  pbl_link_options(${LIBNL_LDFLAGS})
endif()
pbl_library_sources_ifdef(CONFIG_WIFI_SHELL shell.c)
