# Wi-Fi

A Wi-Fi controller that runs the 802.11 MAC itself: it scans, joins a network
as a station and moves Ethernet frames to and from it. It does not
authenticate. The frames of the key handshake reach the user next to the
others, told apart by their EtherType; the user derives the keys, installs
them and then opens the port of the connection, which until then only those
frames pass.

Starting a controller powers it and brings it up as a station, which may
include loading its firmware; stopping it powers it off and ends its
connection. Scans and joins are asynchronous: the networks found, the end of
a scan, the outcome of a join, a connection lost and the frames received
reach the callbacks of the user, from the controller's thread or from an
interrupt.

A connected controller keeps its radio on unless told it may sleep between the
beacons of the network: asleep, it hears of what the access point holds for
it at the next beacon, which delays what it receives. A listen interval, set
before joining, makes it wake every few beacons instead, at the price of the
broadcast traffic sent in between.

The [network stack](../samples/subsys/net/wifi.md) is the usual user: its
`wlan0` interface drives the controller with the WPA supplicant, which
selects the network and runs the handshakes. The `wifi` shell command,
`CONFIG_WIFI_SHELL`, drives a controller without the stack, as far as
joining an open network.

| | |
| --- | --- |
| Directory | `drivers/net/wifi` |
| Header | `pbl/drivers/net/wifi.h` |
| Kconfig | `CONFIG_WIFI` |
| Role | `wifi` |
| API | {apidoc}`API reference <drivers_wifi>` |

## Drivers

| Driver | Compatible | Kconfig |
| --- | --- | --- |
| AIC8800D80 family, on SDIO | `aicsemi,aic8800d80` | `CONFIG_WIFI_AIC8800` |

The AIC8800 driver is for the controllers of the AIC8800D80 family, the
AIC8800D40 modules included, on the SDIO bus of an [MMC host](mmc.md), as a
child node of it. The controller has no firmware of its own: at every start
the driver restarts it into its boot ROM, loads the firmware for its
revision, which the build takes from the nonfree libraries, and starts it,
about two seconds in all. `CONFIG_WIFI_AIC8800_FW` and
`CONFIG_WIFI_AIC8800_FW_H` choose the firmware carried, of the standard and
of the H parts, some 340 kB each.

With the optional `enable-gpios`, on the power-on input, the controller is
off until started and after it is stopped. Without it a stopped controller
waits in its boot ROM.

With power save the driver also lets the controller itself sleep, once
nothing has moved on the bus for 30 ms, and wakes it before the next
transfer. An AIC8800D40 module joined to a network and idle then takes about
0.17 W, against 0.38 W with its radio kept on, measured at the 5 V input of
its 3.3 V regulator.

A thread serves the controller. On a host that signals the card interrupt,
`cap-sdio-irq`, it wakes with it; on any other it polls the controller, every
few milliseconds while there is traffic. Received frames wait for the user in
a queue of `CONFIG_WIFI_AIC8800_RX_FIFO_SIZE` bytes, and those that arrive
with it full are dropped.
