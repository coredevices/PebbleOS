# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(
  bitblt.c
  gbitmap.c
  gbitmap_png.c
  gcolor_definitions.c
  gdraw_command.c
  gdraw_command_frame.c
  gdraw_command_image.c
  gdraw_command_list.c
  gpath.c
  gpath_builder.c
  graphics.c
  graphics_bitmap.c
  graphics_circle.c
  graphics_line.c
  graphics_mask.c
  graphics_private.c
  graphics_private_raw.c
  gtransform.c
  gtypes.c
)

# Pixel formats
pbl_library_sources_ifdef(CONFIG_GRAPHICS_DRAW_FORMAT_1BIT 1_bit/bitblt_private.c)
pbl_library_sources_ifdef(CONFIG_GRAPHICS_DRAW_FORMAT_8BIT 8_bit/bitblt_private.c)
