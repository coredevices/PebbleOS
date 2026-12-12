# Networking: Shell

This sample starts the network stack on the board's Ethernet controller,
and leaves it to the `net` shell command. With no address set, the stack
takes link-local ones once the link is up, in `169.254.0.0/16` for IPv4 and
`fe80::/64` for IPv6, so a host plugged in directly reaches it without a
DHCP server. It answers `ping` and `ping6` from such a host. On a network
with a DHCP server, `net ipv4 dhcp` takes the address, gateway and DNS
servers from it, `net resolve` looks names up, `net sntp` asks an NTP
server for the time, setting the clock with `set`, and `net http` gets a page
over HTTP, or over HTTPS with `CONFIG_NET_SHELL_HTTPS` and the CAs of
`CONFIG_NET_SHELL_HTTPS_CA`, once the clock is set.

```text
shell> net ipv4
169.254.42.17/16
shell> net ipv6
fe80::4fb3:b042:fb94:5dbb
shell> net ping 169.254.10.1 2
reply from 169.254.10.1: seq=0 time=1 ms
reply from 169.254.10.1: seq=1 time=0 ms
2 sent, 2 received
shell> net ipv4 set 192.168.1.50/24 192.168.1.1
shell> net ipv4 clear
shell> net ipv4 dhcp
shell> net ipv4
192.168.1.23/24 via 192.168.1.1
shell> net dns
192.168.1.1
shell> net resolve printer.lan
192.168.1.40
fd12:3456::40
shell> net sntp pool.ntp.org set
2026-12-07 18:04:12.371 UTC, delay 23 ms
clock set
shell> net http http://192.168.1.40/
<html><body>printer ready</body></html>
status 200, 39 bytes
```

On a board with several Ethernet controllers each is an interface, which
`net if` lists. The commands that show or set the configuration take the name
of one first, and are for the first interface without:

```text
shell> net if
1: eth0 up mtu 1500 metric 100 02:00:00:12:34:56
2: eth1 down mtu 1500 metric 100 02:00:00:12:34:57
shell> net ipv4 eth1
no address
shell> net ipv4 dhcp eth1
shell> net if metric eth1 50
```

```{pebbleos-sample}
:path: samples/subsys/net/shell
:sources: src/main.c
:output:
```
