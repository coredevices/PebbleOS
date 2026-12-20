# STMicroelectronics STM32L562E-DK (stm32l562e_dk)

## Overview

:::{div} board-card

```{thumbnail} images/stm32l562e_dk.webp
```

:Board: `stm32l562e_dk`
:SoC: ST STM32L562
:::

The STM32L562E-DK is the ST Discovery kit for the STM32L562.

## Hardware

- **SoC**: ST STM32L562QEI6Q, with an Arm Cortex-M33 with single-precision FPU
  running at up to 110 MHz, 512 KiB flash and 256 KiB RAM
- **Clocks**: 32.768 kHz crystal, which trims the internal 4 MHz oscillator
  the PLL takes; no high-speed crystal is fitted
- **Display**: 1.54" 240 × 240 TFT LCD on an ST7789H2, on the 16-bit parallel
  bus of the FMC, with a backlight that is on or off
- **Flash**: 64 MiB Macronix MX25LM51245G Octo-SPI NOR, on OCTOSPI1, run in
  SPI mode
- **Touch**: capacitive touch panel on an FT6x06, on I2C1
- **IMU**: LSM6DSO accelerometer and gyroscope, on I2C1
- **Bluetooth**: BlueNRG-M0A Bluetooth LE module, a BlueNRG-MS, on SPI1, as
  the controller
- **Crypto**: true random number generator and AES coprocessor
- **Analog**: two 12-bit ADCs, and a 12-bit DAC with its output 2 on PA5, A3
  of the Arduino connector
- **Storage**: microSD slot on SDMMC1, with card detect
- **Audio**: CS42L51 codec on SAI1 and I2C1, with its headphone output on the
  audio jack
- **Microphone**: MEMS microphone on DFSDM1
- **Buttons**: a user button, B2, as the select button, and a reset button, B1
- **LEDs**: a red user LED, LD9, the status LED, and a green one, LD10, on a
  pin VDDIO2 supplies, tied to VDD
- **Debug**: STLINK-V3E, with a virtual COM port on USART1, PA9 (TX) and PA10
  (RX), which also powers the board
- **Connectors**: Arduino Uno V3, STMod+ and Pmod

The headset microphone of the codec and USB are not supported yet.

## TrustZone

The SoC must have TrustZone disabled, the TZEN option bit clear, as the board
ships: the firmware runs at the non-secure addresses of the flash and of the
peripherals, which are the only ones then.

## Flashing

The board embeds an ST-LINK, through which the `openocd` runner flashes it.
