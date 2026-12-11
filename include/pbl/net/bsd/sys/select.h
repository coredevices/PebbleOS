/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

// The C library's, which other headers of it may be in the middle of including
#include_next <sys/select.h>

int pbl_net_bsd_select(int n, fd_set *readfds, fd_set *writefds, fd_set *exceptfds,
                       struct timeval *timeout);

#undef select
#define select(n, readfds, writefds, exceptfds, timeout) \
  pbl_net_bsd_select(n, readfds, writefds, exceptfds, timeout)
