# Networking: UDP echo

This sample runs a UDP echo service on port 7, over IPv4 and IPv6, for a
minute, each family on a thread of its own waiting in `pbl_net_recvfrom()`.
The stack takes link-local addresses once the link is up, which `net ipv4` and
`net ipv6` show on the console. From a host plugged in:

```shell
echo hello | nc -u -w1 169.254.x.y 7
echo hello | nc -6 -u -w1 fe80::…%en7 7
```

```{pebbleos-sample}
:path: samples/subsys/net/echo
:sources: src/main.c
:output:
```
