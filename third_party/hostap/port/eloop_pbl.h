/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

/**
 * @brief Run a function on the thread of the event loop.
 *
 * The supplicant is not thread safe: every call into it from another thread goes through here.
 *
 * @param fn Function.
 * @param ctx Its argument.
 * @return 0, or @c -ENOBUFS with too many calls waiting.
 */
int eloop_pbl_post(void (*fn)(void *ctx), void *ctx);
