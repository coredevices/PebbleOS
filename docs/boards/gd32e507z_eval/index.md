# GigaDevice GD32E507Z-EVAL (gd32e507z_eval)

## Overview

:::{div} board-card

```{thumbnail} images/gd32e507z_eval.webp
```

:Board: `gd32e507z_eval`, `gd32e507z_eval/can`, `gd32e507z_eval/ethernet`
:SoC: GigaDevice GD32E507
:::

The GD32E507Z-EVAL is the GigaDevice evaluation board for the GD32E507.

## Hardware

- **SoC**: GigaDevice GD32E507ZET6, with an Arm Cortex-M33 with
  single-precision FPU running at up to 180 MHz, 512 KiB flash and 128 KiB
  RAM
- **Clocks**: 25 MHz and 32.768 kHz crystals
- **Flash**: 16 Mbit SPI/SQPI NOR flash, 1 Gbit NAND flash and a 2 Kbit I2C
  EEPROM
- **Display**: 3.2" TFT LCD of 240 by 320 pixels on an ILI9320, with resistive
  touch, on the external memory controller
- **Audio**: I2S DAC with a headphone jack
- **Ethernet**: 10/100 Mbit/s, on RJ45
- **USB**: USB high-speed, on mini-AB
- **CAN**: one transceiver
- **Buttons**: a five-way switch, keys A, B, C, D and center, and a reset key
- **LEDs**: four user LEDs, LED1 to LED4, on PG10 to PG13; LED1 is the status
  LED
- **Debug**: GD-Link, a CMSIS-DAP probe, on a mini-USB port that also powers
  the board

## Console

The console is on USART0, PA9 (TX) and PA10 (RX), which a USB to serial
converter takes to its own mini-USB port. JP13 gives those pins to the
converter in position 1-2, and to the USB port in position 2-3.

## Ethernet

The Ethernet controller connects over RMII to a DP83848 PHY at MDIO address
1, which a 50 MHz oscillator clocks. Four jumpers share its lines with other
parts of the board, and give them to the PHY in position 2-3:

| Jumper | Pin | Line |
|--------|-----|------|
| JP10 | PB15 | Interrupt |
| JP14 | PB13 | TXD1 |
| JP15 | PB12 | TXD0 |
| JP16 | PA7 | CRS_DV |

The reset of the PHY is the reset of the board. Nothing uses its interrupt,
and the link is polled.

`gd32e507z_eval/ethernet` is the board with the four jumpers so: it has the
Ethernet controller, and not the touch panel.

## Keys

The keys of the five-way switch pull their pins low: A is on PA0, B on PC13,
C on PF13, D on PF14 and the center one on PF15. PC13 and PF13 interrupt
through the same line of the EXTI, which serves one port at a time, so key
C is left out.

## Display

The panel is on chip select NE1 of the external memory controller, with its
16 data lines on PD0, PD1, PD8 to PD10, PD14, PD15 and PE7 to PE15, and
address line A23, on PE2, as its register select. Its reset is the reset of
the board and its backlight is always on, so a panel turned off is white.
Boards come with panels on different driver ICs: the one supported is the
ILI9320, which reads 0x9320 as its driver code.

The display takes RGB565. A frame of it, of 150 KiB, does not fit in the RAM
of the SoC.

## Touch

The touch panel is resistive, on an XPT2046 controller on SPI0: PA5 (SCK),
PA6 (MISO) and PA7 (MOSI), with its chip select on PG4 and its pen interrupt
on PG5. JP16 gives PA7 to the controller in position 1-2, as the board
comes, and to the Ethernet PHY in position 2-3. The readings taken for the
edges of the panel are those of one board, and differ somewhat from a panel
to the next.

## CAN

The transceiver, an SN65HVD230 with a 120 Ω termination across the bus, is on
CAN0 remapped to PD0 (RX) and PD1 (TX), which are also two data lines of the
display. P2 and P3 give those pins to the transceiver in position 2-3, and
so take them from the display.

`gd32e507z_eval/can` is the board with P2 and P3 so: it has the CAN bus, and
not the display.

## EEPROM

The EEPROM is an AT24C02, of 256 bytes in pages of 8, at address 0x50 of
I2C0: PB6 (SCL) and PB7 (SDA), with pull-ups on the board. The bus runs at
400 kHz.

## USB

The USB connector is on the USBHS controller, a device at high speed through
the PHY embedded in the SoC, which runs on the USB PLL: 480 MHz from the
25 MHz crystal. VBUS is not sensed: its pin, PA9, is the console (JP13), so
the device takes the bus as connected whenever it runs.

## RTC

The RTC counts the 32.768 kHz crystal, in the backup domain of the SoC: it
keeps the time through a reset, and through a power cycle with a battery in
BT1.

## Random numbers

The SoC has no random number generator. The board gets its random numbers
from TIMER4, which measures the periods of the internal 40 kHz oscillator:
they vary by a few counts of the 180 MHz clock from one to the next. The
generator hashes 1024 of them into a seed, which takes some 25 ms, and
derives the numbers from it. The entropy of the oscillator is not
characterized by its vendor, so the generator is not one to make
long-lived keys with.

## Serial flash

The serial flash is a GD25Q16, of 2 MiB, on the SQPI controller: PF8 (CLK),
PF6 (CSN), PF0 (D0), PF4 (D1), PF2 (D2) and PF10 (D3). The controller drives
D2 and D3 low outside its quad modes, which holds a flash that has its quad
mode disabled, as this one comes: the board keeps the two lines high as
GPIOs, and reads the flash on two lines, at up to 45 MHz.

## Flash layout

The image takes the whole flash of the SoC, the `code` partition. The serial
flash has no partitions.

## Flashing

The `probe-rs` runner flashes the board through its GD-Link.
