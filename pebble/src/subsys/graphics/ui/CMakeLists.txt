# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(
  action_bar_layer.c
  action_menu_hierarchy.c
  action_menu_layer.c
  action_menu_theme.c
  action_menu_window.c
  app_window_click_glue.c
  app_window_stack.c
  bitmap_layer.c
  click.c
  content_indicator.c
  crumbs_layer.c
  inverter_layer.c
  layer.c
  menu_layer.c
  menu_layer_system_cells.c
  menu_text_scroll.c
  number_window.c
  path_layer.c
  recognizer/pan.c
  recognizer/recognizer.c
  recognizer/manager.c
  recognizer/swipe.c
  recognizer/tap.c
  recognizer/touch_nav.c
  recognizer/velocity.c
  rotate_bitmap_layer.c
  rotbmp_pair_layer.c
  scroll_layer.c
  shadows.c
  simple_menu_layer.c
  status_bar_layer.c
  text_layer.c
  text_layer_flow.c
  window.c
  window_manager.c
  window_stack.c
  window_stack_animation.c
  window_stack_animation_rect.c
)

pbl_library_sources_ifdef(CONFIG_GRAPHICS_DISPLAY_ROUND window_stack_animation_round.c)
