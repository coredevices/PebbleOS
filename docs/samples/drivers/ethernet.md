# Ethernet: Frames

This sample starts the board's Ethernet controller, waits for the link, then
for ten seconds sends a broadcast frame a second, with a local experimental
EtherType, and counts the frames it receives. Plugged into a host, the frames
show up in a capture on its interface, and the host's own traffic on link up
is what the board receives.

```{pebbleos-sample}
:path: samples/drivers/ethernet
:sources: src/main.c
:output:
```
