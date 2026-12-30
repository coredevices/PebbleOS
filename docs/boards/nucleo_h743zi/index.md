# STMicroelectronics NUCLEO-H743ZI (nucleo_h743zi)

## Overview

:::{div} board-card

```{thumbnail} images/nucleo_h743zi.webp
```

:Board: `nucleo_h743zi`
:SoC: ST STM32H743
:::

The NUCLEO-H743ZI is the ST Nucleo-144 board for the STM32H743.

## Hardware

- **SoC**: ST STM32H743ZIT6, with an Arm Cortex-M7 with double-precision FPU
  running at up to 400 MHz, 2 MiB flash and 1 MiB RAM
- **Clocks**: 8 MHz from the ST-LINK, into the HSE in bypass, and a
  32.768 kHz crystal
- **Ethernet**: 10/100 Mbit/s, on RJ45, with a LAN8742A PHY on RMII at MDIO
  address 0
- **USB**: USB OTG full-speed, on micro-AB, as a device
- **Buttons**: a user button, B1, as the select button, and a reset button
- **LEDs**: three user LEDs: green, LD1, the status LED, blue, LD2, and red,
  LD3
- **Debug**: ST-LINK/V2-1, with a virtual COM port on USART3, PD8 (TX) and
  PD9 (RX), which also powers the board
- **Connectors**: ST Zio, which takes Arduino Uno V3 shields, and ST morpho

## Connectors

The Zio header, CN7 to CN10, is described twice: its Arduino Uno pins, A0 to
A5 and D0 to D15, as the Arduino header shields refer to, with I2C1 on D14
and D15 and USART6 on D0 and D1, and the whole of it, A0 to A8 and D0 to D71,
as the Zio header. The morpho header is CN11, its left connector, and CN12,
its right one.

Some pins of the headers are also wired on the board:

- D11 and D71, both PA7, to the Ethernet PHY through JP6, and D18, PB13,
  through JP7: Ethernet and those pins cannot be used together
- D33, PB0, to the green LED
- D31 and D56 are the same pin, PE2
- A4 and A5 are PF5 and PF10, as the board ships; they do not carry I2C1
- PA13 and PA14, on the morpho header, are the debug port of the ST-LINK

## Flashing

The board embeds an ST-LINK, through which the `openocd` runner flashes it.
