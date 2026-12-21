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

The `wifi` shell command, `CONFIG_WIFI_SHELL`, drives a controller as far as
joining an open network.

| | |
| --- | --- |
| Directory | `drivers/net/wifi` |
| Header | `pbl/drivers/net/wifi.h` |
| Kconfig | `CONFIG_WIFI` |
| Role | `wifi` |
| API | {apidoc}`API reference <drivers_wifi>` |
