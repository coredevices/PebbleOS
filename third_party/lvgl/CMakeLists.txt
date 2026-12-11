# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# LVGL takes its options from the CONFIG_LV_* symbols, not from an lv_conf.h
pbl_compile_definitions(LV_CONF_SKIP LV_LVGL_H_INCLUDE_SIMPLE)
pbl_include_directories(
  ${PBL_MODULES_DIR}/lvgl/include
  ${PBL_MODULES_DIR}/lvgl/include/lvgl
  ${PBL_MODULES_DIR}/lvgl
  port/include
)

# Only what the CONFIG_LV_* symbols turn on is compiled. The drivers of LVGL, its other
# renderers and what needs libraries that are not here are never built.
pbl_library_named(lvgl)
pbl_library_kind(stlib)
pbl_library_compile_options(-w)

# Core
pbl_library_sources_glob(
  ${PBL_MODULES_DIR}/lvgl/src/*.c
  ${PBL_MODULES_DIR}/lvgl/src/core/*.c
  ${PBL_MODULES_DIR}/lvgl/src/display/*.c
  ${PBL_MODULES_DIR}/lvgl/src/draw/*.c
  ${PBL_MODULES_DIR}/lvgl/src/draw/convert/*.c
  ${PBL_MODULES_DIR}/lvgl/src/font/lv_font.c
  ${PBL_MODULES_DIR}/lvgl/src/font/binfont_loader/*.c
  ${PBL_MODULES_DIR}/lvgl/src/font/fmt_txt/*.c
  ${PBL_MODULES_DIR}/lvgl/src/fs/lv_fs.c
  ${PBL_MODULES_DIR}/lvgl/src/image/lv_bin_decoder.c
  ${PBL_MODULES_DIR}/lvgl/src/image/lv_image_decoder.c
  ${PBL_MODULES_DIR}/lvgl/src/indev/*.c
  ${PBL_MODULES_DIR}/lvgl/src/layouts/*.c
  ${PBL_MODULES_DIR}/lvgl/src/logging/*.c
  ${PBL_MODULES_DIR}/lvgl/src/misc/*.c
  ${PBL_MODULES_DIR}/lvgl/src/misc/cache/*.c
  ${PBL_MODULES_DIR}/lvgl/src/misc/cache/class/*.c
  ${PBL_MODULES_DIR}/lvgl/src/misc/cache/instance/*.c
  ${PBL_MODULES_DIR}/lvgl/src/osal/lv_os.c
  ${PBL_MODULES_DIR}/lvgl/src/osal/lv_os_none.c
  ${PBL_MODULES_DIR}/lvgl/src/stdlib/*.c
  ${PBL_MODULES_DIR}/lvgl/src/themes/*.c
  ${PBL_MODULES_DIR}/lvgl/src/tick/*.c
)

# Standard library
pbl_library_sources_ifdef(CONFIG_LV_USE_BUILTIN_MALLOC
  ${PBL_MODULES_DIR}/lvgl/src/stdlib/builtin/lv_mem_core_builtin.c
  ${PBL_MODULES_DIR}/lvgl/src/stdlib/builtin/lv_tlsf.c
)
pbl_library_sources_ifdef(CONFIG_LV_USE_BUILTIN_STRING ${PBL_MODULES_DIR}/lvgl/src/stdlib/builtin/lv_string_builtin.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_BUILTIN_SPRINTF
  ${PBL_MODULES_DIR}/lvgl/src/stdlib/builtin/lv_sprintf_builtin.c
)
pbl_library_sources_ifdef(CONFIG_LV_USE_CLIB_MALLOC ${PBL_MODULES_DIR}/lvgl/src/stdlib/clib/lv_mem_core_clib.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_CLIB_STRING ${PBL_MODULES_DIR}/lvgl/src/stdlib/clib/lv_string_clib.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_CLIB_SPRINTF ${PBL_MODULES_DIR}/lvgl/src/stdlib/clib/lv_sprintf_clib.c)

# Software renderer
pbl_library_sources_glob_ifdef(CONFIG_LV_USE_DRAW_SW
  ${PBL_MODULES_DIR}/lvgl/src/draw/sw/*.c
  ${PBL_MODULES_DIR}/lvgl/src/draw/sw/blend/*.c
)
pbl_library_sources_ifdef(CONFIG_LV_USE_SNAPSHOT ${PBL_MODULES_DIR}/lvgl/src/draw/snapshot/lv_snapshot.c)

# Fonts
pbl_library_sources_ifdef(CONFIG_LV_FONT_DEJAVU_16_PERSIAN_HEBREW
  ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_dejavu_16_persian_hebrew.c
)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_8 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_8.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_10 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_10.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_12 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_12.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_14 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_14.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_16 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_16.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_18 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_18.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_20 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_20.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_22 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_22.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_24 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_24.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_26 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_26.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_28 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_28.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_30 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_30.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_32 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_32.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_34 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_34.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_36 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_36.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_38 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_38.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_40 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_40.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_42 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_42.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_44 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_44.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_46 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_46.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_48 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_48.c)
pbl_library_sources_ifdef(CONFIG_LV_DEMO_BENCHMARK_ALIGNED_FONTS
  ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_14_aligned.c
)
pbl_library_sources_ifdef(CONFIG_LV_FONT_MONTSERRAT_28_COMPRESSED
  ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_montserrat_28_compressed.c
)
pbl_library_sources_ifdef(CONFIG_LV_FONT_SOURCE_HAN_SANS_SC_14_CJK
  ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_source_han_sans_sc_14_cjk.c
)
pbl_library_sources_ifdef(CONFIG_LV_FONT_SOURCE_HAN_SANS_SC_16_CJK
  ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_source_han_sans_sc_16_cjk.c
)
pbl_library_sources_ifdef(CONFIG_LV_FONT_UNSCII_8 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_unscii_8.c)
pbl_library_sources_ifdef(CONFIG_LV_FONT_UNSCII_16 ${PBL_MODULES_DIR}/lvgl/src/font/lv_font_unscii_16.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_FONT_MANAGER
  ${PBL_MODULES_DIR}/lvgl/src/font/font_manager/lv_font_manager.c
  ${PBL_MODULES_DIR}/lvgl/src/font/font_manager/lv_font_manager_recycle.c
)
pbl_library_sources_ifdef(CONFIG_LV_USE_IMGFONT ${PBL_MODULES_DIR}/lvgl/src/font/imgfont/lv_imgfont.c)

# File systems, image decoders and compression
pbl_library_sources_ifdef(CONFIG_LV_USE_FS_MEMFS ${PBL_MODULES_DIR}/lvgl/src/fs/lv_fs_memfs.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_BMP ${PBL_MODULES_DIR}/lvgl/src/image/lv_bmp.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_LODEPNG
  ${PBL_MODULES_DIR}/lvgl/src/image/lv_lodepng.c
  ${PBL_MODULES_DIR}/lvgl/src/libs/lodepng/lodepng.c
)
pbl_library_sources_ifdef(CONFIG_LV_USE_TJPGD ${PBL_MODULES_DIR}/lvgl/src/image/lv_tjpgd.c ${PBL_MODULES_DIR}/lvgl/src/libs/tjpgd/tjpgd.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_SVG
  ${PBL_MODULES_DIR}/lvgl/src/image/svg/lv_svg.c
  ${PBL_MODULES_DIR}/lvgl/src/image/svg/lv_svg_decoder.c
  ${PBL_MODULES_DIR}/lvgl/src/image/svg/lv_svg_parser.c
  ${PBL_MODULES_DIR}/lvgl/src/image/svg/lv_svg_render.c
  ${PBL_MODULES_DIR}/lvgl/src/image/svg/lv_svg_token.c
)
pbl_library_sources_ifdef(CONFIG_LV_USE_LZ4_INTERNAL ${PBL_MODULES_DIR}/lvgl/src/libs/lz4/lz4.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_RLE ${PBL_MODULES_DIR}/lvgl/src/libs/rle/lv_rle.c)

# Layouts and themes
pbl_library_sources_ifdef(CONFIG_LV_USE_FLEX ${PBL_MODULES_DIR}/lvgl/src/layouts/flex/lv_flex.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_GRID ${PBL_MODULES_DIR}/lvgl/src/layouts/grid/lv_grid.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_THEME_DEFAULT ${PBL_MODULES_DIR}/lvgl/src/themes/default/lv_theme_default.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_THEME_MONO ${PBL_MODULES_DIR}/lvgl/src/themes/mono/lv_theme_mono.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_THEME_SIMPLE ${PBL_MODULES_DIR}/lvgl/src/themes/simple/lv_theme_simple.c)

# Widgets
pbl_library_sources_ifdef(CONFIG_LV_USE_ANIMIMG ${PBL_MODULES_DIR}/lvgl/src/widgets/animimage/lv_animimage.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_ARC ${PBL_MODULES_DIR}/lvgl/src/widgets/arc/lv_arc.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_ARCLABEL ${PBL_MODULES_DIR}/lvgl/src/widgets/arclabel/lv_arclabel.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_BAR ${PBL_MODULES_DIR}/lvgl/src/widgets/bar/lv_bar.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_BARCODE
  ${PBL_MODULES_DIR}/lvgl/src/widgets/barcode/lv_barcode.c
  ${PBL_MODULES_DIR}/lvgl/src/libs/barcode/code128.c
)
pbl_library_sources_ifdef(CONFIG_LV_USE_BUTTON ${PBL_MODULES_DIR}/lvgl/src/widgets/button/lv_button.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_BUTTONMATRIX
  ${PBL_MODULES_DIR}/lvgl/src/widgets/buttonmatrix/lv_buttonmatrix.c
)
pbl_library_sources_ifdef(CONFIG_LV_USE_CALENDAR
  ${PBL_MODULES_DIR}/lvgl/src/widgets/calendar/lv_calendar.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/calendar/lv_calendar_chinese.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/calendar/lv_calendar_header_arrow.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/calendar/lv_calendar_header_dropdown.c
)
pbl_library_sources_ifdef(CONFIG_LV_USE_CANVAS ${PBL_MODULES_DIR}/lvgl/src/widgets/canvas/lv_canvas.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_CHART ${PBL_MODULES_DIR}/lvgl/src/widgets/chart/lv_chart.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_CHECKBOX ${PBL_MODULES_DIR}/lvgl/src/widgets/checkbox/lv_checkbox.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_DROPDOWN ${PBL_MODULES_DIR}/lvgl/src/widgets/dropdown/lv_dropdown.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_GIF ${PBL_MODULES_DIR}/lvgl/src/widgets/gif/lv_gif.c ${PBL_MODULES_DIR}/lvgl/src/libs/gif/gif.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_IMAGE ${PBL_MODULES_DIR}/lvgl/src/widgets/image/lv_image.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_IMAGEBUTTON ${PBL_MODULES_DIR}/lvgl/src/widgets/imagebutton/lv_imagebutton.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_IME_PINYIN ${PBL_MODULES_DIR}/lvgl/src/widgets/ime/lv_ime_pinyin.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_KEYBOARD ${PBL_MODULES_DIR}/lvgl/src/widgets/keyboard/lv_keyboard.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_LABEL ${PBL_MODULES_DIR}/lvgl/src/widgets/label/lv_label.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_LED ${PBL_MODULES_DIR}/lvgl/src/widgets/led/lv_led.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_LINE ${PBL_MODULES_DIR}/lvgl/src/widgets/line/lv_line.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_LIST ${PBL_MODULES_DIR}/lvgl/src/widgets/list/lv_list.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_MENU ${PBL_MODULES_DIR}/lvgl/src/widgets/menu/lv_menu.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_MSGBOX ${PBL_MODULES_DIR}/lvgl/src/widgets/msgbox/lv_msgbox.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_OBJ_PROPERTY
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_animimage_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_arc_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_bar_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_buttonmatrix_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_chart_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_checkbox_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_dropdown_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_image_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_keyboard_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_label_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_led_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_line_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_menu_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_obj_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_roller_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_scale_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_slider_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_span_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_spinbox_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_spinner_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_style_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_switch_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_table_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_tabview_properties.c
  ${PBL_MODULES_DIR}/lvgl/src/widgets/property/lv_textarea_properties.c
)
pbl_library_sources_ifdef(CONFIG_LV_USE_QRCODE
  ${PBL_MODULES_DIR}/lvgl/src/widgets/qrcode/lv_qrcode.c
  ${PBL_MODULES_DIR}/lvgl/src/libs/qrcode/qrcodegen.c
)
pbl_library_sources_ifdef(CONFIG_LV_USE_ROLLER ${PBL_MODULES_DIR}/lvgl/src/widgets/roller/lv_roller.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_SCALE ${PBL_MODULES_DIR}/lvgl/src/widgets/scale/lv_scale.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_SLIDER ${PBL_MODULES_DIR}/lvgl/src/widgets/slider/lv_slider.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_SPAN ${PBL_MODULES_DIR}/lvgl/src/widgets/span/lv_span.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_SPINBOX ${PBL_MODULES_DIR}/lvgl/src/widgets/spinbox/lv_spinbox.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_SPINNER ${PBL_MODULES_DIR}/lvgl/src/widgets/spinner/lv_spinner.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_SWITCH ${PBL_MODULES_DIR}/lvgl/src/widgets/switch/lv_switch.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_TABLE ${PBL_MODULES_DIR}/lvgl/src/widgets/table/lv_table.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_TABVIEW ${PBL_MODULES_DIR}/lvgl/src/widgets/tabview/lv_tabview.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_TEXTAREA ${PBL_MODULES_DIR}/lvgl/src/widgets/textarea/lv_textarea.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_TILEVIEW ${PBL_MODULES_DIR}/lvgl/src/widgets/tileview/lv_tileview.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_WIN ${PBL_MODULES_DIR}/lvgl/src/widgets/win/lv_win.c)

# Others
pbl_library_sources_ifdef(CONFIG_LV_USE_FILE_EXPLORER
  ${PBL_MODULES_DIR}/lvgl/src/others/file_explorer/lv_file_explorer.c
)
pbl_library_sources_ifdef(CONFIG_LV_USE_FRAGMENT
  ${PBL_MODULES_DIR}/lvgl/src/others/fragment/lv_fragment.c
  ${PBL_MODULES_DIR}/lvgl/src/others/fragment/lv_fragment_manager.c
)
pbl_library_sources_ifdef(CONFIG_LV_USE_TRANSLATION ${PBL_MODULES_DIR}/lvgl/src/others/translation/lv_translation.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_MONKEY ${PBL_MODULES_DIR}/lvgl/src/debugging/monkey/lv_monkey.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_PROFILER
  ${PBL_MODULES_DIR}/lvgl/src/debugging/profiler/lv_profiler_builtin.c
  ${PBL_MODULES_DIR}/lvgl/src/debugging/profiler/lv_profiler_builtin_posix.c
)
pbl_library_sources_ifdef(CONFIG_LV_USE_SYSMON ${PBL_MODULES_DIR}/lvgl/src/debugging/sysmon/lv_sysmon.c)
pbl_library_sources_ifdef(CONFIG_LV_USE_TEST
  ${PBL_MODULES_DIR}/lvgl/src/debugging/test/lv_test_display.c
  ${PBL_MODULES_DIR}/lvgl/src/debugging/test/lv_test_display_egl.c
  ${PBL_MODULES_DIR}/lvgl/src/debugging/test/lv_test_fs.c
  ${PBL_MODULES_DIR}/lvgl/src/debugging/test/lv_test_helpers.c
  ${PBL_MODULES_DIR}/lvgl/src/debugging/test/lv_test_indev.c
  ${PBL_MODULES_DIR}/lvgl/src/debugging/test/lv_test_indev_gesture.c
  ${PBL_MODULES_DIR}/lvgl/src/debugging/test/lv_test_screenshot_compare.c
)

# Demos
pbl_library_sources_ifdef(CONFIG_LV_BUILD_DEMOS ${PBL_MODULES_DIR}/lvgl/demos/lv_demos.c)
pbl_library_sources_glob_ifdef(CONFIG_LV_USE_DEMO_BENCHMARK RECURSE ${PBL_MODULES_DIR}/lvgl/demos/benchmark/*.c)
pbl_library_sources_glob_ifdef(CONFIG_LV_USE_DEMO_KEYPAD_AND_ENCODER
  RECURSE ${PBL_MODULES_DIR}/lvgl/demos/keypad_encoder/*.c
)
pbl_library_sources_glob_ifdef(CONFIG_LV_USE_DEMO_MUSIC RECURSE ${PBL_MODULES_DIR}/lvgl/demos/music/*.c)
pbl_library_sources_glob_ifdef(CONFIG_LV_USE_DEMO_RENDER RECURSE ${PBL_MODULES_DIR}/lvgl/demos/render/*.c)
pbl_library_sources_glob_ifdef(CONFIG_LV_USE_DEMO_STRESS RECURSE ${PBL_MODULES_DIR}/lvgl/demos/stress/*.c)
pbl_library_sources_glob_ifdef(CONFIG_LV_USE_DEMO_WIDGETS RECURSE ${PBL_MODULES_DIR}/lvgl/demos/widgets/*.c)

pbl_library_named(lvgl_port)
pbl_library_sources(port/src/pbl_lvgl.c)
pbl_library_sources_ifdef(CONFIG_LVGL_DRAW_GPU port/src/pbl_lvgl_draw_gpu.c)
