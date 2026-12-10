/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

//! Host end of a UART: the console is the terminal unless given a TCP port;
//! the QEMU one is a TCP port, or the page in a browser; Bluetooth HCI and the
//! general purpose one connect to a TCP port or open a serial device. Each is
//! otherwise not connected.
enum pbl_uart_posix__channel {
  PBL_UART_POSIX__CONSOLE,
  PBL_UART_POSIX__QEMU,
  PBL_UART_POSIX__BT_HCI,
  PBL_UART_POSIX__SERIAL,
  PBL_UART_POSIX__NUM_CHANNELS,
};

void pbl_uart_posix__bottom_start(enum pbl_uart_posix__channel channel);

void pbl_uart_posix__bottom_write(enum pbl_uart_posix__channel channel, uint8_t c);

//! Whether the receive interrupt is enabled. A channel with flow control holds
//! its bytes until it is.
bool pbl_uart_posix__rx_enabled(enum pbl_uart_posix__channel channel);

//! A byte came in. Called by the bottom, from a thread of its own.
void pbl_uart_posix__rx(enum pbl_uart_posix__channel channel, uint8_t c);
