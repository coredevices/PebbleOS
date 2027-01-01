# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

set(sources
  gentle_wake_ramp.c
  vibe_client.c
  vibe_intensity.c
  vibe_score.c
  vibe_score_info.c
)
pbl_library()
pbl_library_sources(${sources})
pbl_library_sources_ifdef(CONFIG_SHELL shell.c)
