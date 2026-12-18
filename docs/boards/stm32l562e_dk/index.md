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
- **Buttons**: a user button, B2, as the select button, and a reset button, B1
- **LEDs**: a red user LED, LD9, the status LED, and a green one, LD10
- **Debug**: STLINK-V3E, with a virtual COM port on USART1, PA9 (TX) and PA10
  (RX), which also powers the board
- **Connectors**: Arduino Uno V3, STMod+ and Pmod

The touch panel, the Octo-SPI flash, the audio codec, the
Bluetooth module, the IMU, the microSD slot, USB and the green LED, whose
port needs the VDDIO2 supply declared valid, are not supported yet.

## TrustZone

The SoC must have TrustZone disabled, the TZEN option bit clear, as the board
ships: the firmware runs at the non-secure addresses of the flash and of the
peripherals, which are the only ones then.

## Flashing

The board embeds an ST-LINK, through which the `openocd` runner flashes it.
