# SiFli SF32LB57x-DPI-HDK (sf32lb57_dpi_hdk)

## Overview

:::{div} board-card

```{thumbnail} images/sf32lb57_dpi_hdk.webp
```

:Board: `sf32lb57_dpi_hdk`, `sf32lb57_dpi_hdk/sdmmc1`
:SoC: SiFli SF32LB57
:::

The SF32LB57x-DPI-HDK is the SiFli development kit for the SF32LB57, with
the SoC on a plug-in module. PebbleOS supports it with the SF32LB57-V-MOD-M2-E
module, which carries an SF32LB579V6EN6.

## Hardware

- **SoC**: SiFli SF32LB579V6EN6, with two Arm STAR-MC1 (Armv8-M) application
  cores with FPU, a Bluetooth Low Energy controller on its own core, and
  512 KiB SRAM
- **Flash**: 16 MiB Puya PY25Q128HA NOR in the SoC package, and two more on
  the module
- **PSRAM**: 16 MiB HyperRAM in the SoC package
- **Clocks**: 48 MHz crystal
- **Buttons**: three user buttons and a reset button
- **Microphones**: two analog MEMS microphones, U9 on ADC1P with H46 and U10
  on PA10 (ADC2P) with H47, powered from the codec's microphone bias
- **Speaker**: Nsiway NS4150B class D amplifier on the codec DAC, to J12, with
  H42 for its 5 V supply and H43 on 1-2 for its enable on PA51
- **USB**: WCH CH343P USB to UART bridge on the debug UART, and a full-speed
  USB port, both on USB-C
- **Storage**: two microSD card slots, J4 on SDMMC2 with a 4-bit bus and J5
  on SDMMC1 with a 1-bit bus
- **Wi-Fi**: footprint U6 for an AIC8800D40 Wi-Fi 6 module, on SDMMC2
- **Debug**: SWD header
- **CAN**: CAN1 on header H59 (RX on PA09, TX on PA08), with 3.3 V on H60,
  for an external transceiver
- **Camera**: 24-pin DVP connector FPC4 on the digital camera interface,
  with the 24 MHz input clock of the sensor from GPTIM2 on PA28 and its I2C
  on I2C1 (PA22 and PA23), shared with the touchscreen of the quad SPI LCD
  connector
- **Connectors**: 8080, quad SPI and RGB LCD, PDM microphones, and pin
  headers with the GPIOs
- **Power**: from USB or a battery. Both USB-C connectors, through H49 and
  H56, feed the VBUS input of the PMU, whose charger tells the USB controller
  whether USB power is present: with the DBG connector plugged in, it always is

## microSD slots

J4 is always available. J5 shares its pins with CAN1 (PA08 and PA09) and with
the U10 microphone (PA10): `sf32lb57_dpi_hdk/sdmmc1` has J5 instead of both,
so its microphone records U9 only.

Both slots pull the same card detect line low, TF_DET, which H17 on 1-2 wires
to PA11. It is the card detect of J4 on `sf32lb57_dpi_hdk` and of J5 on
`sf32lb57_dpi_hdk/sdmmc1`, where a card in J4 is looked for at boot only.

## Wi-Fi module

The U6 footprint, which takes one of several modules, is on the pins of the J4
slot, SDMMC2, with a 4-bit bus and its interrupt on DAT1:
`sf32lb57_dpi_hdk/wifi_aic8800d40` has an AIC8800D40 module instead of J4. H41
feeds the 3.3 V regulator of the module and H40 its enable input, pulled up
there and on no pin of the microcontroller: the module restarts, and is off,
only with H40 open. Its boot ROM logs on TP10, a UART at 921600 baud.

## Add-ons

### SiFli 1.85" AMOLED module

[`sifli_lcm_1p85`](../../addons/sifli_lcm_1p85/index.md), on the quad SPI LCD
connector, with jumpers H14, H15, H16 and H20 fitted.

### OmniVision OV2640 DVP module

[`dvp_ov2640`](../../addons/dvp_ov2640/index.md), on the DVP camera
connector, with:

- H26 to H37 on 2-3, which wire the bus to PA26 to PA33 and PA37 to PA40.
  The pins on 1-2 are those of the microSD slots, CAN1 and the U10
  microphone; those on 2-3 are shared with the 8080 and RGB LCD connectors
- H21 fitted, and H22, H23 and H25 on 1-2, for the 2.8 V analog, 1.2 V core
  and 2.8 V I/O supplies
- H14, H15 and H16 fitted, for the I2C bus and its pull-ups

RESET and PWDN of the module are strapped on the board.

### GalaxyCore GC032A DVP module

[`dvp_gc032a`](../../addons/dvp_gc032a/index.md), on the DVP camera
connector, with the jumpers of the OV2640 module. The sensor has no 1.2 V
core supply, so H23 is not needed.

## Flashing

The board embeds a USB to UART converter, on the DBG USB-C connector,
connected to the debug UART, through which the `sftool` runner flashes it.
