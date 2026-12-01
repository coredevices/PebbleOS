# Nordic nRF54LM20 DK (nrf54lm20dk)

## Overview

:::{div} board-card

```{thumbnail} images/nrf54lm20dk.webp
```

:Board: `nrf54lm20dk/cpuapp`, `nrf54lm20dk/cpuflpr`
:SoC: Nordic nRF54LM20A
:::

The nRF54LM20 DK is the Nordic development kit for the nRF54LM20A. Each core
is a board of its own: `nrf54lm20dk/cpuapp` for the Arm application core, which
runs as secure code, and `nrf54lm20dk/cpuflpr` for the FLPR, the RISC-V
coprocessor.

## Hardware

- **SoC**: [Nordic nRF54LM20A](https://www.nordicsemi.com/Products/nRF54LM20A),
  with an Arm Cortex-M33 with FPU at 128 MHz, an RV32EMC coprocessor (the
  FLPR) at 128 MHz, an
  integrated Bluetooth Low Energy radio, a high-speed USB controller,
  2036 KiB RRAM and 511 KiB RAM
- **Clocks**: 32 MHz and 32.768 kHz crystals, on the internal load
  capacitors
- **Power**: VREGMAIN runs from its DC/DC converter, whose inductor is fitted
- **Buttons**: four user buttons, Button 0 to 3 as keys 0 to 3, Button 0 also
  waking the board from power-off, and a reset button
- **LEDs**: four green user LEDs, LED0 the status LED
- **Flash**: 8 MiB Macronix MX25R6435F SPI NOR, on SPIM00 (P2.01 SCK,
  P2.02 MOSI, P2.04 MISO, P2.05 CS) at 8 MHz
- **USB**: the high-speed USB controller on the nRF USB connector, as a
  device, connected while the connector's VBUS is present
- **Crypto**: the CRACEN of the SoC, for random numbers, SHA-256 and AES
- **Debug**: SEGGER J-Link OB interface MCU, with two virtual COM ports, on
  UARTE20, P1.16 (TX) and P1.17 (RX), and on UARTE30, P0.06 (TX) and P0.07
  (RX), which also powers the kit

The radio runs the Nordic SoftDevice Controller from the nonfree libraries,
under the NimBLE host.

The FLPR firmware is stored in the last 96 KiB of the RRAM, and runs from the
top 96 KiB of the RAM, code and data together, with UARTE30 for its console.
Once it has set up the clocks, the application core copies it there and starts
it (`nordic,auto-boot`), when its part of the RRAM holds an image. The
application core owns the rest of the kit, 415 KiB of RAM with it.

## Flashing

The board embeds a J-Link, through which the `nrfutil` runner flashes it.
