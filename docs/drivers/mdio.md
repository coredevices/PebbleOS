# MDIO

The management bus of Ethernet PHYs, as IEEE 802.3 clause 22 defines it: up
to 32 PHYs on a bus, each with 32 registers of 16 bits. A PHY is a child of
its bus in the devicetree, at the address its `reg` gives. The bus is often
part of the Ethernet controller, as a child node of it.

| | |
| --- | --- |
| Directory | `drivers/net/mdio` |
| Header | `pbl/drivers/net/mdio.h` |
| Kconfig | `CONFIG_MDIO`, selected by the drivers of the PHYs on a bus |
| API | {apidoc}`API reference <drivers_mdio>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| DesignWare Ethernet QoS MDIO | `snps,dwmac-mdio` | `CONFIG_ETH_DWMAC` |
