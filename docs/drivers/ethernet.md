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

