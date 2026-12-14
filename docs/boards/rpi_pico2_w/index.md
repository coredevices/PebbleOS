# Raspberry Pi Pico 2 W (rpi_pico2_w)

## Overview

:::{div} board-card

```{thumbnail} images/rpi_pico2_w.webp
```

:Board: `rpi_pico2_w`
:SoC: Raspberry Pi RP2350A
:::

The Raspberry Pi Pico 2 W is the development board for the Raspberry Pi RP2350A
with an onboard Infineon CYW43439 wireless controller. PebbleOS runs on
Cortex-M33 Core 0, as secure code.

## Hardware

- **SoC**: Raspberry Pi RP2350A, with dual Arm Cortex-M33 cores with FPU at
  150 MHz and 520 KiB SRAM
- **Flash**: 4 MiB external QSPI NOR flash, mapped for execute-in-place
- **Clocks**: 12 MHz crystal oscillator (`XOSC`), feeding `PLL_SYS` at 150 MHz
  and `PLL_USB` at 48 MHz
- **Console**: PL011 UART0 on GPIO0 (TX) and GPIO1 (RX) at 1000000 baud
- **Debug**: 3-pin SWD header compatible with the Raspberry Pi Debug Probe
  (CMSIS-DAP)

## Flashing

Connect a CMSIS-DAP probe (such as the Raspberry Pi Debug Probe) to the SWD
header and flash with the `openocd` runner.
