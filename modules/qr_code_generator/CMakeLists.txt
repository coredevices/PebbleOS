# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

set(sources ${PBL_MODULES_DIR}/qr_code_generator/c/qrcodegen.c qrcodegen_ext.c)
set(includes include ${PBL_MODULES_DIR}/qr_code_generator/c)
pbl_include_directories(${includes})
pbl_library_named(qr_code_generator)
pbl_library_kind(stlib)
pbl_library_sources(${sources})
pbl_library_compile_definitions(QRCODEGEN_TEST)
pbl_library_compile_options(-Wno-type-limits)
