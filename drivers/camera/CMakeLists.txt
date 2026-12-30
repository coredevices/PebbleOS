# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(camera.c)
pbl_library_sources_ifdef(CONFIG_CAMERA_SF32LB57_DCMI sf32lb57_dcmi.c)
