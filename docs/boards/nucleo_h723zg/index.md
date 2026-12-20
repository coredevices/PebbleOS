# STMicroelectronics NUCLEO-H723ZG (nucleo_h723zg)

## Overview

:::{div} board-card

```{thumbnail} images/nucleo_h723zg.webp
```

:Board: `nucleo_h723zg`
:SoC: ST STM32H723
:::

The NUCLEO-H723ZG is the ST Nucleo-144 board for the STM32H723.

## Hardware

- **SoC**: ST STM32H723ZGT6, with an Arm Cortex-M7 with double-precision FPU
  running at up to 550 MHz, 1 MiB flash and 564 KiB RAM. Above 520 MHz it
  takes the CPU frequency boost of its option bytes, which the board ships
  with.
- **Clocks**: 8 MHz from the ST-LINK, into the HSE in bypass, and a
  32.768 kHz crystal
- **Ethernet**: 10/100 Mbit/s, on RJ45, with a LAN8742A PHY on RMII at MDIO
  address 0
- **USB**: USB OTG at full speed, on micro-AB, as a device
- **Buttons**: a user button, B1, as the select button, and a reset button
- **LEDs**: three user LEDs: green, LD1, the status LED, yellow, LD2, and red,
  LD3
- **Debug**: STLINK-V3E, with a virtual COM port on USART3, PD8 (TX) and PD9
  (RX), which also powers the board
- **Connectors**: ST Zio, which takes Arduino Uno V3 shields, and ST morpho

## Connectors

The Zio header, CN7 to CN10, is described twice: its Arduino Uno pins, A0 to
A5 and D0 to D15, as the Arduino header shields refer to, with I2C1 on D14
and D15 and USART1 on D0 and D1, and the whole of it, A0 to A8 and D0 to D70,
as the Zio header. The morpho header is CN11, its left connector, and CN12,
its right one.

The headers are described as the solder bridges of the board ship:

- D38, D71 and D72 are not connected: their pins, PE6, PE9 and PB2, are D59,
  D6 and D27
- D11 is PB5, as D22 is, and D31 and D56 are the same pin, PE2
- A4 and A5 are PC2 and PF10; they do not carry I2C1
- PC14, PC15, PH0, PH1, PA11 and PA12 are not connected to the morpho header

Some pins of the headers are also wired on the board:

- D18, PB13, to the Ethernet PHY through JP6: Ethernet and that pin cannot be
  used together
- D33, PB0, to the green LED
- PA13 and PA14, on the morpho header, are the debug port of the ST-LINK

## Flashing

The board embeds an ST-LINK, through which the `openocd` runner flashes it.
