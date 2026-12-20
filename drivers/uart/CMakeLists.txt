# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_library()
pbl_library_sources(uart.c)
pbl_library_sources_ifdef(CONFIG_UART_QEMU qemu.c)
pbl_library_sources_ifdef(CONFIG_UART_RTT rtt.c)
pbl_library_sources_ifdef(CONFIG_UART_POSIX posix/posix.c)
pbl_library_sources_ifdef(CONFIG_UART_NRF5 nrf5.c)
pbl_library_sources_ifdef(CONFIG_UART_NRF54L nrf54l.c)
pbl_library_sources_ifdef(CONFIG_UART_SF32LB sf32lb.c)
pbl_library_sources_ifdef(CONFIG_UART_STM32 stm32.c)
pbl_library_sources_ifdef(CONFIG_UART_DW_APB dw_apb.c)
pbl_library_sources_ifdef(CONFIG_UART_PAC55XX pac55xx.c)
pbl_library_sources_ifdef(CONFIG_UART_PL011 pl011.c)
pbl_library_sources_ifdef(CONFIG_UART_SHELL shell.c)
pbl_host_sources_ifdef(CONFIG_UART_POSIX posix/bottom.c)
