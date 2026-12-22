# Networking: Wi-Fi

This sample starts the network stack on the board's Wi-Fi controller, whose
interface is `wlan0`, and leaves it to the `net` shell command. `net wifi
start` powers the controller, `net wifi scan` lists the networks around and
`net wifi connect` joins one, open or with its passphrase. Once joined
the interface is up, as `net if` shows, and the rest is as on any interface: `net ipv4 dhcp` takes the
address, gateway and DNS servers from the network, `net resolve` looks names
up and `net ping` sends echo requests. `net wifi ps on` lets the radio sleep
between the beacons of the network, which delays what the station receives,
and `net wifi listen 3`, before joining, makes that every third beacon.

With a passphrase the station joins with WPA3 where the access point offers
it and with WPA2 otherwise, and without one with Enhanced Open where offered.
`-a wpa2`, `-a wpa3` or `-a owe` takes one of them only. `-b` picks the
access point by its address, `-B 5` or `-B 2.4` a band, `-f` a channel by
its frequency, and `-H` asks for a network that hides its name; `net wifi
scan` takes the band, channel and a name too, and `-p` only listens.
`net wifi status` shows the network joined, its security, the signal and
the rate, or why joining failed: a passphrase the access point refused, no
access point found. The station keeps to the channels and power of the country its access point
announces while joined to it, and of `CONFIG_WIFI_COUNTRY` otherwise, the
rules that hold nearly anywhere by default, which only listen on 5 GHz.
`net wifi country`, as `net wifi country DE`, sets one to keep to instead,
which a device that has to ask for networks on 5 GHz before joining one
needs, and `net wifi country auto` follows the access point again. `net
wifi mac`, while stopped, sets another MAC address.

`net wifi save`, with the options and arguments of `net wifi connect`, saves
a network, `net wifi saved` lists the saved networks and `net wifi forget`
removes one. The station joins whichever saved network it finds when it
starts, the first saved first, and `net wifi connect` with no network does
the same. The sample keeps the saved networks in a file on a RAM disk, so
they last until the next reset. Joined, the station looks for a better
access point of its network every 30 seconds while the signal is below
`CONFIG_NET_WIFI_SIGNAL_THRESHOLD`, and moves to it; `net wifi status` tells
the signal is low, and `net wifi signal -75` sets another threshold.

The station can be an access point instead. `net wifi ap start`, with a
name and a passphrase, starts a network that WPA2 and WPA3 stations join
alike, and without a passphrase an open one; `-a wpa2` or `-a wpa3` takes
one of them only, `-f` a channel by its frequency and `-H` hides the name.
`net wifi status` then lists the stations joined. Set an address on
`wlan0` before, and `net ipv4 server start` leases the following ones to
the stations, as the router and DNS server of the network; `net ipv4 server
leases` shows them. `net wifi ap stop` ends the network.

```text
shell> net wifi start
shell> net wifi scan
02:00:00:12:34:56 2437 MHz  -52 dBm wpa2/3 workshop
02:00:00:65:43:21 5220 MHz  -71 dBm wpa3   workshop-5g
02:00:00:aa:bb:cc 2412 MHz  -80 dBm owe    guests
shell> net wifi connect workshop correct-horse-battery
shell> net wifi status
state connected, network 'workshop'
bssid 02:00:00:12:34:56, 2437 MHz, wpa3 mfp, -52 dBm, 65000 kbit/s
shell> net if
1: wlan0 up mtu 1500 metric 100 02:00:00:02:a2:f7
shell> net ipv4 dhcp
shell> net ipv4
192.168.1.23/24 via 192.168.1.1
shell> net ping 192.168.1.1 2
reply from 192.168.1.1: seq=0 time=4 ms
reply from 192.168.1.1: seq=1 time=3 ms
2 sent, 2 received
shell> net wifi save workshop correct-horse-battery
shell> net wifi saved
1: 'workshop', auto, passphrase
shell> net wifi disconnect
shell> net wifi stop
shell> net wifi start
shell> net wifi status
state connected, network 'workshop'
bssid 02:00:00:12:34:56, 2437 MHz, wpa3 mfp, -52 dBm, 65000 kbit/s
shell> net wifi stop
shell> net wifi start
shell> net ipv4 set wlan0 192.168.4.1/24
shell> net wifi ap start workshop-ap correct-horse-battery
shell> net ipv4 server start
shell> net wifi status
state access point, network 'workshop-ap'
bssid 02:00:00:02:a2:f7, 2412 MHz, wpa2/3, 1 stations
station 02:00:00:aa:01:02
shell> net ipv4 server leases
02:00:00:aa:01:02 192.168.4.2 3592 s
shell> net wifi ap stop
```

```{pebbleos-sample}
:path: samples/subsys/net/wifi
:sources: src/main.c
:output:
```
