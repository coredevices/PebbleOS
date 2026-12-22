/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/*
 * The SF32LB58 MPI is the SF32LB52 one (sf32lb52_mpi.h) without its calibration registers, with
 * shorter delay lines in MISCR and a shorter timeout in WDTR, which has no enable bit.
 */

/* Register bit definitions */

#define SF32LB58_MPI_MISCR_DQSDLY_MASK PBL_GENMASK(11, 8)
#define SF32LB58_MPI_MISCR_SCKDLY_MASK PBL_GENMASK(15, 12)
#define SF32LB58_MPI_MISCR_SCKINV      PBL_BIT(16)
