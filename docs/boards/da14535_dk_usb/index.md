# Renesas DA14535 USB development kit (da14535_dk_usb)

## Overview

:::{div} board-card

:Board: `da14535_dk_usb`
:SoC: Renesas DA14535
:::

The DA14535-00FXDEVKT-U is the Renesas USB development kit for the
DA14535, with an on-board J-Link debugger that also gives the host a serial
port.

## Hardware

- **SoC**: Renesas DA14535, with an Arm Cortex-M0+ running at 16 MHz,
  64 KiB RAM, which the image runs from, and a Bluetooth Low Energy radio
- **Clocks**: a 32 MHz crystal and no 32 kHz crystal: the low power clock
  comes from the RCX oscillator, which the 32 MHz crystal calibrates
- **Flash**: U2, a 2 Mbit Adesto AT25DF021A SPI flash on P0_0 (MOSI), P0_1
  (CS), P0_3 (MISO) and P0_4 (SCK), which the boot ROM loads the image from
- **LED**: D7, on P0_9
- **Button**: SW2, on P0_11
- **Debugger**: J-Link OB on the USB connector, with SWD on P0_2 (SWCLK) and
  P0_10 (SWDIO)

### DIP switches

DIP switch S1 connects the SoC's pins to the parts of the kit:

| Switch | Pin | Function | Default |
|--------|-----|----------|---------|
| 1 | VBAT_HIGH | SPI flash power | on |
| 2 to 5 | P0_0, P0_4, P0_1, P0_3 | SPI flash | on |
| 6, 7 | P0_3, P0_4 | Serial port CTS and RTS | off |
| 8, 9 | P0_1, P0_0 | Serial port RX and TX | off |
| 10, 11 | P0_2, P0_10 | SWD | on |
| 12 | P0_5 | Single-wire serial port | on |

The console is UART2, which transmits on P0_5 to the debugger's serial port
through the single-wire link of switch 12, at 115200 baud. The link loops
what the host sends back to it.

## Flash layout

The boot ROM reads an 8-byte header at the start of the flash, then copies
the image that follows into RAM and runs it. The `code` partition takes the
first 64 KiB of the flash, as much as the RAM holds, and the `storage`
partition the rest.

## Flashing

The `jlink` runner programs the boot header and the image into the SPI
flash through the on-board J-Link.
