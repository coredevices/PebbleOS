# SiFli SF32LB58-DevKit-LCD (sf32lb58_devkit_lcd)

## Overview

:::{div} board-card

```{thumbnail} images/sf32lb58_devkit_lcd.webp
```

:Board: `sf32lb58_devkit_lcd`
:SoC: SiFli SF32LB58
:::

The SF32LB58-DevKit-LCD is the SiFli development board for the SF32LB58, with
the SoC on an SF32LB58-MOD module.

## Hardware

- **SoC**: SiFli SF32LB586VDD36, with an Arm STAR-MC1 (Armv8-M) application
  core with FPU and 2 MiB SRAM
- **Flash**: 1 MiB NOR in the SoC package, on MPI5, which the boot ROM boots
  from and PebbleOS runs from
- **PSRAM**: two of 16 MiB in the SoC package, 16 bits wide at 144 MHz, on
  MPI1, the external RAM, and MPI2
- **Storage**: a microSD card slot on SDMMC2, with a 4-bit bus
- **Clocks**: 48 MHz and 32.768 kHz crystals
- **Buttons**: two user buttons, KEY1 as the select button and KEY2 as the
  down button, and a reset button
- **LEDs**: a green LED on PB47, the status LED, and a blue one on PB48
- **CAN**: CAN1, on PA00 (TX) and PA03 (RX), to an external transceiver
- **Backlight**: PWM on PA42, on the DSI and DPI display connectors
- **Touch**: I2C4, on the display connectors
- **USB**: high-speed device on a USB-C connector, and USB to UART bridge on
  another one, with the debug UART, USART1 on PA31 (TX) and PA32 (RX), on its
  second port

## Flashing

The `sftool` runner flashes the board through the USB to UART bridge, with the
boot ROM in download mode: fit the MODE jumper and power the board up. Remove
the jumper and power it up again to run the firmware.
