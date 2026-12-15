# Pebble Time (snowy)

## Overview

:::{div} board-card

```{thumbnail} images/snowy.webp
```

:Board: `snowy`
:Revisions: `bb2`, `dvt`
:SoC: ST STM32F439
:::

The Pebble Time is a rectangular color watch from Pebble Technology, built
around the ST STM32F439. The board describes the SoC, its clock tree, the
debug console, the RTC, which also counts the system time, the buttons, the
watchdog and the RNG.

## Revisions

- `bb2`: the bigboard, a development board with the watch's components and an
  FTDI FT4232H for JTAG and the debug console
- `dvt`: the watch

```{figure} images/snowy-bb2.webp
Snowy bigboard II
```

## Hardware

- **SoC**: ST STM32F439, with an Arm Cortex-M4 with single-precision FPU,
  1 MiB flash, 192 KiB SRAM and 64 KiB core-coupled RAM, running at 96 MHz
  from the PLL on the 16 MHz HSI
- **Debug**: USART3 on PC10 (TX) and PC11 (RX), on test pads inside the
  watch, and on channel C of the FT4232H on the bigboard
- **RTC**: on the external 32.768 kHz clock on the LSE pins; it also counts
  the system time, at 1024 Hz, and wakes the CPU from Stop mode
- **Buttons**: Back, Up, Select and Down on PG4, PG3, PG1 and PG2, active low
- **Watchdog**: the IWDG, on the LSI
- **RNG**: on the 48 MHz output of the PLL
- **External flash**: 16 MiB Spansion S29VS128R parallel NOR on the FMC,
  read in synchronous bursts at 48 MHz through its window at 0x60000000,
  with its reset on PD2
- **IMU**: Bosch BMI160 accelerometer and gyroscope on SPI1, on PA5 (SCK),
  PA6 (MISO), PA7 (MOSI) and PA4 (chip select), its INT1 on PG5 and INT2 on
  PG6
- **Magnetometer**: NXP MAG3110 on I2C1, on PB6 (SCL) and PB9 (SDA), its
  data ready interrupt on PF14
- **Vibration motor**: driven in both directions through an H-bridge, from
  the PWM of TIM10 channel 1 on PB8 at 22 kHz, 50% holding it still; PF4
  enables the H-bridge
- **PMIC**: Maxim MAX14690 on I2C1, its interrupt on PG7, with the LDOs of
  the display and the microphone and the battery charger, charging the
  original 150 mAh cell to 4.3 V
- **Battery voltage**: the battery divided by 3 on the MON pin of the PMIC,
  on PA1, ADC2 channel 1
- **Die temperature**: the temperature sensor on ADC1, with its factory
  calibration; the ADCs run from the 1.8 V rail

## Flashing

The image starts at the beginning of the embedded flash, in place of the
watch's own bootloader. The `openocd` runner flashes the bigboard through
JTAG on channel A of its FT4232H. A closed watch has no debug access.
