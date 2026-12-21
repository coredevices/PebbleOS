# Networking: Wi-Fi

This sample starts the network stack on the board's Wi-Fi controller, whose
interface is `wlan0`, and leaves it to the `net` shell command. `net wifi
start` powers the controller, `net wifi scan` lists the networks around and
`net wifi connect` joins one, open or with its WPA2 passphrase. Once joined
the interface is up, as `net if` shows, and the rest is as on any interface: `net ipv4 dhcp` takes the
address, gateway and DNS servers from the network, `net resolve` looks names
up and `net ping` sends echo requests. `net wifi ps on` lets the radio sleep
between the beacons of the network, which delays what the station receives,
and `net wifi listen 3`, before joining, makes that every third beacon.

```text
shell> net wifi start
shell> net wifi scan
02:00:00:12:34:56 2437 MHz  -52 dBm secure workshop
02:00:00:65:43:21 5220 MHz  -71 dBm secure workshop-5g
02:00:00:aa:bb:cc 2412 MHz  -80 dBm open   guests
shell> net wifi connect workshop correct-horse-battery
shell> net if
1: wlan0 up mtu 1500 metric 100 02:00:00:02:a2:f7
shell> net ipv4 dhcp
shell> net ipv4
192.168.1.23/24 via 192.168.1.1
shell> net ping 192.168.1.1 2
reply from 192.168.1.1: seq=0 time=4 ms
reply from 192.168.1.1: seq=1 time=3 ms
2 sent, 2 received
shell> net wifi disconnect
shell> net wifi stop
```

```{pebbleos-sample}
:path: samples/subsys/net/wifi
:sources: src/main.c
:output:
```
