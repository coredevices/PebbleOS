# Networking: Echo with BSD sockets

This sample runs the echo service of [](echo.md) written for the BSD socket
API instead: `getaddrinfo()` gives the addresses to serve on, and one thread
waits in `select()` for the datagrams, which are sent back, and for the TCP
connections, taken one at a time. It includes the standard headers, which the
`pbl_net_bsd` CMake library puts in its include path. From a host plugged in:

```shell
echo hello | nc -u -w1 169.254.x.y 7
echo hello | nc -w1 169.254.x.y 7
echo hello | nc -6 -w1 fe80::…%en7 7
```

```{pebbleos-sample}
:path: samples/subsys/net/bsd_echo
:sources: src/main.c
:output:
```
