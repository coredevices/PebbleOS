/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/shell/shell.h>

PBL_SHELL_SUBCMD_SET_CREATE(sub_bt);
PBL_SHELL_CMD_REGISTER(bt, sub_bt, "Bluetooth", nullptr);
