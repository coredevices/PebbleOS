# SiFli SF32LB52-DevKit-ULP (sf32lb52_devkit_ulp)

## Overview

:::{div} board-card

```{thumbnail} images/sf32lb52_devkit_ulp.webp
```

:Board: `sf32lb52_devkit_ulp`
:SoC: SiFli SF32LB52
:::

The SF32LB52-DevKit-ULP is a development kit for the SF32LB52 in a wearable
format, with the SoC on an SF32LB52-MOD-1-N16R8 module.

```{figure} images/sf32lb52_devkit_ulp-module.webp
Side of the module, the pin header and the connectors
```

```{figure} images/sf32lb52_devkit_ulp-panel.webp
Side under the panel, with its connector and the microSD slot
```

## Hardware

- **SoC**: SiFli SF32LB525UC6, chip revision A3, with an Arm STAR-MC1
  (Armv8-M) application core with FPU at 240 MHz, a Bluetooth controller on
  its own core, and 512 KiB SRAM
- **Clocks**: 48 MHz and 32.768 kHz crystals on the module, the second for the
  RTC, the low-power timers and Bluetooth
- **Flash**: 16 MiB XTX XT25F128F quad SPI NOR on the module
- **PSRAM**: 8 MiB Xccela octal PSRAM in the SoC package
- **Display**: 390 × 450 AMOLED on a CO5300, on quad SPI, with its frame in
  the PSRAM
- **Touch**: capacitive touch panel on an FT6146, on I2C1
- **GPU**: ePIC 2D graphics engine
- **IMU**: LSM6DS3TR-C accelerometer and gyroscope, on I2C3
- **Magnetometer**: MMC5603NJ, on I2C3
- **Light sensor**: LTR-303ALS, on I2C3
- **Charger**: AW32001 on I2C2, for a single-cell battery on the BAT
  connector, whose voltage the ADC of the SoC measures
- **Storage**: microSD slot on SPI1, with card detect
- **Speaker**: Nsiway NS4150B class D amplifier on the codec DAC, to the SPK
  connector
- **Microphone**: analog MEMS microphone, on the codec ADC
- **Haptics**: PWM output for a vibration motor, on the VIB pads
- **Buttons**: KEY1 as the back button and KEY2 as the select button
- **LEDs**: a WS2812B RGB LED, the status LED, and a green power LED
- **Debug**: WCH CH340N USB to UART bridge on the debug UART, on USB-C, which
  also powers the board
- **Connectors**: 30-pin header with power, the debug UART, SPI1, two I2C
  buses and the USB of the SoC

The USB-C connector only reaches the USB to UART bridge. The USB controller of
the SoC, on the header, is not supported yet.

## Flashing

The board embeds a USB to UART converter, on the USB-C connector, connected to
the debug UART, through which the `sftool` runner flashes it.
