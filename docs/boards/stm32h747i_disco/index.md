# STMicroelectronics STM32H747I-DISCO (stm32h747i_disco)

## Overview

:::{div} board-card

```{thumbnail} images/stm32h747i_disco.webp
```

:Board: `stm32h747i_disco/m7`, `stm32h747i_disco/m7/eth`, `stm32h747i_disco/m4`
:SoC: ST STM32H747
:::

The STM32H747I-DISCO is the ST Discovery kit for the dual-core STM32H747.
Each core is a board of its own: `stm32h747i_disco/m7` for the Cortex-M7 and
`stm32h747i_disco/m4` for the Cortex-M4.

## Hardware

- **SoC**: ST STM32H747XIH6, with an Arm Cortex-M7 with double-precision FPU
  and an Arm Cortex-M4 with single-precision FPU, 2 MiB flash and 1 MiB RAM
- **SDRAM**: 32 MiB
- **Flash**: two 64 MiB Quad-SPI NOR flashes
- **Clocks**: 25 MHz and 32.768 kHz crystals
- **Display**: 4" 800 × 480 TFT LCD with capacitive touch, on a MIPI DSI
  daughterboard
- **Audio**: SAI audio codec with a headset jack, and digital MEMS
  microphones
- **Ethernet**: 10/100 Mbit/s, on RJ45
- **USB**: USB OTG high-speed, on micro-AB
- **Storage**: microSD card slot
- **Buttons**: four-way joystick with select, a user button and a reset
  button
- **LEDs**: four user LEDs, green, orange, red and blue
- **Debug**: ST-LINK/V3E, with a virtual COM port, which also powers the kit
- **Connectors**: Arduino Uno V3, STMod+ and 8-bit camera

## Ethernet

Ethernet does not work on the kit as it ships: the MDC line of the PHY, on
PC1, goes to the data output of the digital microphone instead. Closing SB8
and opening SB21 connects PC1 to the PHY; the microphone no longer works
then.

The manual also gives PE2 to a line it names ETH_nINT, by removing R87 and
closing SB17. The PHY gives its reference clock on the pin it shares with its
interrupt, so that line cannot be the interrupt: measured, it is high while
the link runs at 100 Mbit/s and low otherwise, as the speed LED. Nothing uses
it, and the link is polled.

```{figure} images/ethernet-rework.webp
The rework on the top side of the kit: SB8 and SB17 closed, R87 removed,
SB21 open
```

`stm32h747i_disco/m7/eth` is the Cortex-M7 of a kit reworked so: it has the
Ethernet controller, with its LAN8742A PHY at MDIO address 0, and not the
microphone.

## Low power

The system reaches Stop and Standby only once both cores stop. The Cortex-M4
does not boot at reset on this kit: the Cortex-M7 starts it (`st,auto-boot`),
and it has to run firmware that idles. A Cortex-M4 left held keeps the system
out of both, and the Cortex-M7 warns of it at power-off.

## Flashing

The board embeds an ST-LINK, through which the `openocd` runner flashes it.
