# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_add_subdirectory_ifdef(CONFIG_GRAPHICS_DRAW draw)
pbl_add_subdirectory_ifdef(CONFIG_GRAPHICS_FONTS fonts)
pbl_add_subdirectory_ifdef(CONFIG_GRAPHICS_TEXT text)
pbl_add_subdirectory_ifdef(CONFIG_GRAPHICS_ANIMATION animation)
pbl_add_subdirectory_ifdef(CONFIG_GRAPHICS_UI ui)
