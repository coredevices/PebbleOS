# UART

A serial port queues the bytes written to it in a transmit buffer, which its
interrupt sends. It hands received bytes to a callback from its interrupt
while reception is enabled.

Users include `include/pbl/drivers/uart.h`, where the port is opaque. Port
drivers include `include/pbl/drivers/uart/driver.h`, which adds the port
structure, its operations and the calls only drivers make, as
`pbl_uart_receive()`.

| | |
| --- | --- |
| Directory | `drivers/uart` |
| Headers | `pbl/drivers/uart.h`, `pbl/drivers/uart/driver.h` |
| Kconfig | `CONFIG_UART`, enabled by the application |
| API | {apidoc}`API reference <drivers_uart>` |

## Transmit buffer

Every port has a buffer of `CONFIG_UART_TX_BUF_SIZE` bytes, and
`pbl_uart_write()` queues bytes in it: a thread waits only for room, and the
port's interrupt sends them. Threads write in turns, so any number of them may
write to a port. A write of up to 128 bytes is queued in one piece, so text
written from interrupts lands between writes, not inside them.

Where waiting is not possible, in an interrupt or with interrupts or the
scheduler locked, a write is still queued whole: without room, the oldest
queued bytes go out polled until it fits, so the order holds. A write longer
than the buffer goes out polled after what is queued. `pbl_uart_flush()` sleeps
until the port has sent everything, or sends it polled where it cannot sleep.

`pbl_uart_poll_out()` sends a byte polled, after what is queued. It is for
code that cannot rely on interrupts: an early console, before the device model
is initialized, and code that stops the system.

A driver implements `tx_start()` and `tx_stop()`. From its interrupt it takes
contiguous bytes with `pbl_uart_tx_claim()`, one at a time for a register or
many for DMA, reports them with `pbl_uart_tx_done()` and, once the buffer is
empty, calls `pbl_uart_tx_idle()`. A port that takes bytes without making the
writer wait uses `pbl_uart_tx_start_polled()` as its `tx_start()`.

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| Nordic nRF5 UART Controller | `nordic,nrf52832-uarte` | `CONFIG_UART_NRF5` |
| SiFli SF32LB UART Controller | `sifli,sf32lb52-usart` | `CONFIG_UART_SF32LB` |
| ST STM32 UART Controller | `st,stm32h7-uart` | `CONFIG_UART_STM32` |
| GigaDevice GD32 USART | `gd,gd32e507-usart` | `CONFIG_UART_GD32` |
| QEMU Simple UART | `qemu,pebble-simple-uart` | `CONFIG_UART_QEMU` |
| SEGGER RTT | — | `CONFIG_UART_RTT` |
| POSIX UART | — | `CONFIG_UART_POSIX` |

## SEGGER RTT

The RTT port (`RTT_UART`) is a channel of the [RTT](../subsystems/rtt.md)
control block, which a debug probe reads and writes over SWD while the target
runs: a console needs no pins and prints from the first boot log and from the
fault handler. It has no devicetree node; a board makes it its console with
`CONFIG_UART_RTT` and its `console_uart` role. While reception is enabled it
polls on a timer every `CONFIG_UART_RTT_POLL_MS`, which keeps the system out
of its deepest idle states: a console for debugging, not for battery tests.
