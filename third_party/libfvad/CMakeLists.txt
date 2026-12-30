# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

set(fvad_sources
  libfvad/src/fvad.c
  libfvad/src/signal_processing/division_operations.c
  libfvad/src/signal_processing/energy.c
  libfvad/src/signal_processing/get_scaling_square.c
  libfvad/src/signal_processing/resample_48khz.c
  libfvad/src/signal_processing/resample_by_2_internal.c
  libfvad/src/signal_processing/resample_fractional.c
  libfvad/src/signal_processing/spl_inl.c
  libfvad/src/vad/vad_core.c
  libfvad/src/vad/vad_filterbank.c
  libfvad/src/vad/vad_gmm.c
  libfvad/src/vad/vad_sp.c
)

pbl_include_directories(libfvad/include)

pbl_library_named(fvad)
pbl_library_kind(stlib)
pbl_library_sources(${fvad_sources})
