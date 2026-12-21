# QEMU emulator (qemu_pebble)

## Overview

:::{div} board-card

```{thumbnail} images/qemu_pebble.svg
```

:Board: `qemu_pebble`
:Cores: `m4`, `m33`, `rv32`
:Machine: QEMU `pebble`
:::

`qemu_pebble` is a QEMU machine with a set of devices designed for the
emulator. It runs the same ARM code as the hardware boards, on a core for
each of their CPUs, and RISC-V code on the `rv32` core, which no watch
has. The {doc}`../../development/emulation/emulator` page describes how to
run and interact with it.

## Hardware

- **CPU**: Arm Cortex-M4 with 256 KiB SRAM (`m4`), Arm Cortex-M33 with
  512 KiB SRAM and 16 MiB PSRAM (`m33`), or an RV32IMAC hart in machine
  mode with the memory of `m33` (`rv32`); the machine sizes its memory
  from the board's devicetree
- **Interrupts**: the NVIC on the Arm cores. On `rv32`, a CLINT for the
  timer and the software interrupt of the hart, and a PLIC whose source
  n + 1 is line n of the devices
- **Flash**: 4 MiB internal flash holding the firmware, and a 32 MiB
  external flash, both backed by image files on the host
- **Display**: framebuffer of any size and pixel format, in an SDL window
- **Touch**: touchscreen covering the display, driven from the host
- **Buttons**: Back, Up, Select and Down, on four GPIOs driven by the
  host keyboard
- **Speaker**: audio controller playing on the host
- **Serial**: three UARTs, for the debug console, the QEMU serial protocol
  and a Bluetooth HCI controller
- **System**: RTC following the host's local time, watchdog, random number
  generator, and a system controller giving the reset cause and the
  Bluetooth address
- **Simulated**: accelerometer, ambient light sensor, heart rate front end,
  vibration motor, microphone, die temperature and charger, driven over the
  QEMU serial protocol

There is no Bluetooth radio: Bluetooth needs an external HCI controller on
the third UART.

The `rv32` core runs on its own emulator, `qemu-pebble-riscv32`, which has
the same machine and devices as `qemu-pebble`.
Pebble OS on it runs apps compiled for `rv32imc`, the experimental RISC-V
ABI of the app SDK ({doc}`../../sdk/platforms`), which is how that ABI is
tested.
