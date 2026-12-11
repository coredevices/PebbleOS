# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

set(fvad_sources
  ${PBL_MODULES_DIR}/libfvad/src/fvad.c
  ${PBL_MODULES_DIR}/libfvad/src/signal_processing/division_operations.c
  ${PBL_MODULES_DIR}/libfvad/src/signal_processing/energy.c
  ${PBL_MODULES_DIR}/libfvad/src/signal_processing/get_scaling_square.c
  ${PBL_MODULES_DIR}/libfvad/src/signal_processing/resample_48khz.c
  ${PBL_MODULES_DIR}/libfvad/src/signal_processing/resample_by_2_internal.c
  ${PBL_MODULES_DIR}/libfvad/src/signal_processing/resample_fractional.c
  ${PBL_MODULES_DIR}/libfvad/src/signal_processing/spl_inl.c
  ${PBL_MODULES_DIR}/libfvad/src/vad/vad_core.c
  ${PBL_MODULES_DIR}/libfvad/src/vad/vad_filterbank.c
  ${PBL_MODULES_DIR}/libfvad/src/vad/vad_gmm.c
  ${PBL_MODULES_DIR}/libfvad/src/vad/vad_sp.c
)

pbl_include_directories(${PBL_MODULES_DIR}/libfvad/include)

pbl_library_named(fvad)
pbl_library_kind(stlib)
pbl_library_sources(${fvad_sources})
