# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(memc.c)
pbl_library_sources_ifdef(CONFIG_MEMC_SF32LB_MPI sf32lb_mpi.c)
pbl_library_sources_ifdef(CONFIG_MEMC_SF32LB_MPI_OCTAL sf32lb_mpi_octal.c)
pbl_library_sources_ifdef(CONFIG_MEMC_STM32_FMC stm32_fmc.c)
