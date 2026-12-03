# Pebble Time (snowy)

## Overview

:::{div} board-card

:Board: `snowy`
:Revisions: `dvt`
:SoC: ST STM32F439
:::

The Pebble Time is a rectangular color watch from Pebble Technology, built
around the ST STM32F439. The board describes the SoC, its clock tree, the
debug console and the system timer: enough to build and run the samples that
need no other device.

## Hardware

- **SoC**: ST STM32F439, an Arm Cortex-M4 with single-precision FPU, 1 MiB
  flash, 192 KiB SRAM and 64 KiB core-coupled RAM, run at 96 MHz from the
  PLL on the 16 MHz HSI
- **Debug**: USART3 on test pads inside the case, PC10 (TX) and PC11 (RX);
  no SWD access on a closed watch
- **System timer**: the RTC, on the 32.768 kHz LSE; its sub-second counter
  counts time at 256 Hz and alarm A raises the clock events

## Boot

The watch's own bootloader takes the first 16 KiB of the embedded flash and
starts the image at `0x08004000` (`CONFIG_FLASH_OFFSET`). It may have
started the independent watchdog: the early init feeds it once
(`CONFIG_BOARD_STOCK_BOOT_SNOWY`), and nothing feeds it after that.

The board has no runner: the bootloader and the recovery firmware of the
watch must not be overwritten, and a closed watch has no debug access.

## Emulator

The `pebble-snowy-bb` machine of the Pebble QEMU emulates the SoC. It boots
the watch's bootloader from the start of the flash, which then starts the
image, with the console on its third serial port.
