/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

/**
 * @defgroup drivers_remoteproc Remote processor
 * @ingroup drivers
 * @brief Remote processor class.
 *
 * A remote processor runs its own firmware, which the provider boots and halts. Clients reach the
 * firmware through resources the provider describes, such as mailbox channels and shared memory,
 * and hold the processor running between pbl_rproc_boot() and pbl_rproc_shutdown():
 *
 * @code{.c}
 * ret = pbl_rproc_boot(rproc);
 * // talk to the firmware
 * pbl_rproc_shutdown(rproc);
 * @endcode
 *
 * Boots are counted: the first one starts the processor and the last shutdown stops it. Both may
 * wait, so call them from thread context.
 * @{
 */

struct pbl_rproc;

/** @brief The board's processor running the Bluetooth controller. */
extern const struct pbl_rproc *const BT_CONTROLLER;

/**
 * @brief Boot a remote processor, or count one more user if it runs.
 *
 * @param rproc Remote processor.
 * @return 0 on success, -ENODEV if it is not ready, or a negative errno from the provider.
 */
int pbl_rproc_boot(const struct pbl_rproc *rproc);

/**
 * @brief Release a boot, stopping the remote processor if it was the last one.
 *
 * @param rproc Remote processor, booted.
 */
void pbl_rproc_shutdown(const struct pbl_rproc *rproc);

/**
 * @brief Whether a remote processor runs.
 *
 * @param rproc Remote processor.
 */
bool pbl_rproc_is_running(const struct pbl_rproc *rproc);

/** @} */
