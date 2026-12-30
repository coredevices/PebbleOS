# GalaxyCore GC032A DVP module (dvp_gc032a)

## Overview

:::{div} board-card

```{thumbnail} images/dvp_gc032a.webp
```

:Add-on: `dvp_gc032a`
:Connector: 24-pin DVP camera (`dvp-connector`)
:Camera: 320x240, RGB565 or YUYV
:::

A camera module with a GalaxyCore GC032A on a 24-pin flex: a VGA sensor with
its image processor, sending frames over an 8-bit parallel (DVP) bus and
configured over I2C.

## Hardware

- **Sensor**: GalaxyCore GC032A at I2C address `0x21`, clocked at 24 MHz
  from the connector
- **Power**: 2.8 V analog and I/O supplies, from the connector

The page of each board the module fits tells how to set it up there.
