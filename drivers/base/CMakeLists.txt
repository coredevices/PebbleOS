# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(device.c)
pbl_library_sources_ifdef(CONFIG_PM pm_runtime.c)
pbl_library_sources_ifdef(CONFIG_DEVICE_SHELL shell.c)
pbl_iterable_section(devices UNSORTED)
pbl_iterable_section(dev_deps UNSORTED)
