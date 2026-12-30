# OmniVision OV2640 DVP module (dvp_ov2640)

## Overview

:::{div} board-card

```{thumbnail} images/dvp_ov2640.webp
```

:Add-on: `dvp_ov2640`
:Connector: 24-pin DVP camera (`dvp-connector`)
:Camera: up to 800x600, RGB565, YUYV or JPEG
:::

The common camera modules with an OmniVision OV2640 on a 24-pin flex: a
2 megapixel sensor with its image processor, sending frames over an 8-bit
parallel (DVP) bus and configured over I2C.

## Hardware

- **Sensor**: OmniVision OV2640 at I2C address `0x30`, clocked at 24 MHz
  from the connector
- **Power**: 2.8 V analog and I/O supplies and a 1.2 V core supply, from
  the connector

The page of each board the module fits tells how to set it up there.
