# Wi-Fi

A Wi-Fi controller that runs the 802.11 MAC itself: it scans, joins a network
as a station and moves Ethernet frames to and from it. It holds no secret.
The frames of the key handshake reach the user next to the others, told
apart by their EtherType; the user derives the keys, installs them and then
opens the port of the connection, which until then only those frames pass.
WPA3 networks also authenticate before the controller associates: the
controller asks for it, the user exchanges the authentication frames over
the controller and tells it the outcome.

Starting a controller powers it and brings it up as a station, which may
include loading its firmware; stopping it powers it off and ends its
connection. Scans and joins are asynchronous: the networks found, the end of
a scan, the outcome of a join, a connection lost and the frames received
reach the callbacks of the user, from the controller's thread or from an
interrupt.

The country the controller is in decides the channels it uses and its
transmit power, after the rules of the wireless regulatory database: on
some channels it only listens until it hears an access point. The default
is `CONFIG_WIFI_COUNTRY`, `00` for the rules that hold nearly anywhere,
which only listen on the 5 GHz channels and on channels 12 and 13. The
class carries the table, which `tools/wifi/gen_regdom.py` generates from
the database's `db.txt`, and tells the security of a network found by a
scan from its information elements.

A controller can report the signal of its access point crossing a
threshold, either way, which the user takes as the time to look for a
better access point of the network. Asked to join another access point of
the network it is joined to, the controller moves to it, reassociating.

A controller may also be an access point, which the user starts with the
beacon it builds. The authentication and association requests of stations
reach the user as management frames, which it answers over the controller;
it then adds each station that joined to the controller, with its
capabilities, installs its keys and opens its port, and removes it when it
leaves. The outcome of each management frame sent comes back to the user.

A connected controller keeps its radio on unless told it may sleep between the
beacons of the network: asleep, it hears of what the access point holds for
it at the next beacon, which delays what it receives. A listen interval, set
before joining, makes it wake every few beacons instead, at the price of the
broadcast traffic sent in between.

The [network stack](../samples/subsys/net/wifi.md) is the usual user: its
`wlan0` interface drives the controller with the WPA supplicant, which
selects the network and runs the handshakes. The `wifi` shell command,
`CONFIG_WIFI_SHELL`, drives a controller without the stack, as far as
joining an open network, and lists the channels of a country.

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
| nl80211, native builds on Linux | — | `CONFIG_WIFI_NL80211` |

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

The driver takes the channels of the country at every start, and again
when the country changes while started. It can use another MAC address
than the controller's own, and reports the rate it sends at with the signal
strength. The controller takes 40 MHz channels on 2.4 and 5 GHz where the
access point offers them, and reports the signal crossing a threshold.

A thread serves the controller. On a host that signals the card interrupt,
`cap-sdio-irq`, it wakes with it; on any other it polls the controller, every
few milliseconds while there is traffic. Received frames wait for the user in
a queue of `CONFIG_WIFI_AIC8800_RX_FIFO_SIZE` bytes, and those that arrive
with it full are dropped.

The nl80211 driver is the controller of a native build, on the Linux
wireless interface given with the `-w` option (see
{doc}`../development/emulation/native_simulator`). The kernel scans,
authenticates and associates as the controller would, its frames pass a
packet socket, and it reports the signal crossing a threshold. It is also
an access point, the kernel sending the beacons and keeping the stations. A
`mac80211_hwsim` radio makes the interface, talking to the other radios of
its network namespace, on which `hostapd` plays the access points:
{doc}`../development/tests/wifi` run that way. Building it takes libnl.
