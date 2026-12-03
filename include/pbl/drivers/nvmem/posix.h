/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/nvmem/driver.h>

/**
 * @defgroup drivers_nvmem_posix POSIX
 * @ingroup drivers_nvmem
 * @brief @ref drivers_nvmem provider of the words the host keeps across a restart of the
 * process, as retained registers survive a reset.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_nvmem pbl_nvmem_posix;
/** @endcond */

/** @brief The words the host keeps across a restart. */
#define POSIX_NVMEM (&pbl_nvmem_posix)

/** @} */
