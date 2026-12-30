# Qorvo PAC55723EVK1 (pac55723evk1)

## Overview

:::{div} board-card

```{thumbnail} images/pac55723evk1.webp
```

:Board: `pac55723evk1`
:SoC: Qorvo PAC55723
:::

The PAC55723EVK1 is the Qorvo evaluation module for the PAC55723 motor
controller, which it pairs with a three-phase power stage.

## Hardware

- **SoC**: Qorvo PAC55723, with an Arm Cortex-M4 with single-precision FPU
  running at up to 150 MHz, 128 KiB flash and 32 KiB RAM
- **Power**: VIN from 14 V to 36 V, 60 V at most. Above 8 V the SoC's power
  manager brings up the 5 V system, 12 V gate drive, 3.3 V and 1.2 V
  supplies. LEDs D7 and D16 show VIN and the 5 V supply.
- **Power stage**: three half-bridges of six 60 V N-channel MOSFETs, driven by
  the SoC's gate drivers. Each phase has a 10 mΩ low-side shunt, sensed by
  the differential amplifiers of the SoC's analog front end.
- **Buttons**: S1 and S2, on PE1 and PE0

### Connectors

| Connector | Function |
|-----------|----------|
| VIN, GND | Supply, 0.25 in tabs |
| PHASE U, V, W | Motor phases, 0.25 in tabs |
| J1 | SWD: PF1 (SWDIO) and PF0 (SWCLK), with 3.3 V and GND |
| J12 | 20-pin JTAG, with trace clock and one trace data line |
| J7 | CAN, to an external transceiver: PE3 (TX) and PE2 (RX), with 3.3 V and GND |
| J13 | USARTB serial port, the console: PF2 (TX) and PF3 (RX), with 3.3 V and GND; needs R41 fitted |
| J10 | Hall sensors U, V and W on PC4 to PC6, with 3.3 V and GND, a terminal block |
| J8, J9 | Headers with the SoC's pins |

Jumpers JMP1 to JMP3 connect PC4 to PC6 to the Hall sensor inputs of J10, in
position 1-2, or to the DAC1 to DAC3 test points, in position 2-3. The
console and the debug port go through the ET-UARTSWD isolated adapter, which
takes an external SWD probe.

### ET-UARTSWD

```{figure} images/et-uartswd.webp
ET-UARTSWD, with the SWD probe on its left and the cables to the board on
its right
```

The ET-UARTSWD carries the debug lines across digital isolators, so the
host and the probe stay apart from the power stage. Its micro-USB port,
J9, gives the host the serial port: its J3 cable takes the TX and RX lines
to J13 on the board, which needs the 0 ohm R41 fitted, and its J2 cable the
SWD lines, on PF0 and PF1. The SWD probe plugs into the debug headers on its
left.

The board ships without R41, on the serial lines of J13: the console needs a
0 ohm resistor, or a solder bridge, fitted there.

## Flash layout

The image takes the first 112 KiB of the flash, the `code` partition. The
last 16 KiB, the `storage` partition, are left for data.

## Flashing

The `jlink` runner flashes the board through a J-Link connected to the
ET-UARTSWD.

## Recovery

An image that breaks the clocks can leave the SoC with no way to program
it. While a break holds the console's receive pin, PF3, low through a
reset, the boot waits before anything else, and the debugger can take
over. The ET-UARTSWD also holds that line low while PF2 floats low, so the
boot pulls PF2 up while it reads PF3.
