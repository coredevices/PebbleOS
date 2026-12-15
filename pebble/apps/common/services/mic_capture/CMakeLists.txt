# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(mic_capture_syscalls.c)
pbl_library_sources_ifdef(CONFIG_SERVICE_MIC_CAPTURE mic_capture.c)
