# STMicroelectronics NUCLEO-L496ZG (nucleo_l496zg)

## Overview

:::{div} board-card

:Board: `nucleo_l496zg`
:SoC: ST STM32L496
:::

The NUCLEO-L496ZG is the ST Nucleo-144 board for the STM32L496.

## Hardware

- **SoC**: ST STM32L496ZGT6, with an Arm Cortex-M4 with single-precision FPU
  running at up to 80 MHz, 1 MiB flash and 320 KiB RAM
- **Clocks**: the internal MSI oscillator, trimmed by a 32.768 kHz crystal.
  The board feeds the HSE no clock as it ships.
- **USB**: USB OTG full-speed, on micro-AB
- **Buttons**: a user button, B1, as the select button, and a reset button
- **LEDs**: three user LEDs: green, LD1, the status LED, blue, LD2, and red,
  LD3
- **Debug**: ST-LINK/V2-1, with a virtual COM port on LPUART1, PG7 (TX) and
  PG8 (RX), which also powers the board
- **Connectors**: ST Zio, which takes Arduino Uno V3 shields, and ST morpho

## Connectors

The Zio header, CN7 to CN10, is described twice: its Arduino Uno pins, A0 to
A5 and D0 to D15, as the Arduino header shields refer to, with I2C1 on D14
and D15 and USART3 on D0 and D1, and the whole of it, A0 to A8 and D0 to D72,
as the Zio header. The morpho header is CN11, its left connector, and CN12,
its right one.

The headers are described as the solder bridges of the board ship:

- A4 and A5 are PC4 and PC5; they do not carry I2C1
- Some pins are wired to two positions of the Zio header: PA4 to D20 and D24,
  PB4 to D21 and D25, PB0 to D29 and D33, PB10 to D27 and D36, PE12 to D30
  and D39, PE14 to D31 and D38, and PE15 to D28 and D37
- PC14, PC15, PA11 and PA12 are not connected to the morpho header

Some pins of the headers are also wired on the board:

- PG7 and PG8, on the morpho header, to the virtual COM port of the ST-LINK
- PB7, on the morpho header, to the blue LED
- PA13 and PA14, on the morpho header, are the debug port of the ST-LINK

## Flashing

The board embeds an ST-LINK, through which the `openocd` runner flashes it.
