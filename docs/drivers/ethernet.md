# Ethernet

An Ethernet controller with its PHY. Frames go in and out by copy: the user
hands a frame to send in pieces, which the driver gathers into buffers of its
own, and receives each frame into a buffer of the user's, so the controller's
DMA memory never leaves the driver. Frames exclude the preamble and the FCS,
which the controller adds and checks.

The driver checks each received frame before handing it out, and drops those
with a receive error, a bad FCS, a length out of range or spread over several
buffers: what reaches the user is a whole frame of a sane length.

The controller says frames are waiting, or that room to send came back, from
its interrupt; the user receives and sends from a thread. It reports the link
coming up or going down once it matches the speed and duplex of the PHY.

A controller may offload work, as its capabilities say: one with
`PBL_ETH_CAP_TX_CSUM` inserts the IPv4 header checksum and the TCP, UDP, ICMP
or ICMPv6 checksum of IP packets without extension headers, sent with
`PBL_ETH_TX_CSUM` and those checksums left zero.

The MAC address is the one the driver gives, or else is derived from the
microcontroller's unique ID: a locally administered address that stays the
same across boots.

| | |
| --- | --- |
| Directory | `drivers/net/ethernet` |
| Header | `pbl/drivers/net/ethernet.h` |
| Kconfig | `CONFIG_ETHERNET` |
| Role | `ethernet` |
| API | {apidoc}`API reference <drivers_ethernet>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| DesignWare Ethernet QoS, STM32 | `st,stm32-dwmac` | `CONFIG_ETH_DWMAC_STM32` |
| DesignWare Ethernet MAC 10/100, GD32 | `gd,gd32e507-dwmac` | `CONFIG_ETH_DWMAC_GD32` |

The DesignWare drivers, of the versions 3.x (Ethernet MAC 10/100) and 4.x
(Ethernet QoS) of the MAC, keep their descriptors in memory the data cache
does not hold, and a buffer of a whole frame per descriptor,
`CONFIG_ETH_DWMAC_RX_BUFS` to receive and `CONFIG_ETH_DWMAC_TX_BUFS` to send.
The 4.x driver inserts the checksums of the frames sent with
`PBL_ETH_TX_CSUM`; the 3.x one does where the glue of the SoC says the core
can. DMA bursts are as long as `snps,pbl` says, 8 by default, times the
multiplier of the core unless `snps,no-pbl-x8` is set: 8, or 4 in the 3.x
cores with a 4xPBL mode. Each SoC adds its glue around the MAC: on the STM32
it selects the interface to the PHY in SYSCFG, and keeps the system out of
Stop while started, as the MAC clocks stop there. On the GD32 the pins select
the interface, the MAC leaves its reset only with the clock of the PHY
running, it inserts no checksums and its multiplier is 4.
