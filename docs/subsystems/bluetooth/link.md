# Classic link

`pbl/bluetooth/link.h` (`BT_LINK`) owns the connections to peers over
Bluetooth Classic, which the profiles share: it takes them, goes back to a
peer whose link is lost, and puts an idle link in sniff mode. The profiles
are its clients. It only needs NimBLE, with its Classic host, and the
settings files.

| | |
| --- | --- |
| Directory | `subsys/bluetooth/link` |
| Header | `pbl/bluetooth/link.h` |
| Kconfig | `CONFIG_BT_LINK` |
| API | {apidoc}`API reference <bluetooth_link>` |

## Use

The application initializes the host and its key store, names the device and
sets its class through the host, and calls `pbl_bt_link_init()` before the
clients are initialized. Once the host is in sync with its controller,
`pbl_bt_link_start()` lets the peers that know the device connect, and goes
back to a peer.

What is left to the application: advertising and pairing over Low Energy,
and answering the pairing requests over Classic. It gets every event of the
Classic connections of the host, once the subsystem has seen it, through the
function given to `pbl_bt_link_init()`, and answers a request to confirm a
passkey with the host.

| Function | Does |
| --- | --- |
| `pbl_bt_link_listener_register()` | Adds a taker of the events: a client, or the application |
| `pbl_bt_link_start()` | Takes connections, and goes back to a peer |
| `pbl_bt_link_stop()` | Takes no connections, and disconnects from every peer |
| `pbl_bt_link_set_discoverable()` | Lets peers find the device and pair with it over Classic, for a while, or not |
| `pbl_bt_link_connect()`, `pbl_bt_link_disconnect()` | Connect to the peer to go back to, or to a given one, and have the clients connect their services; disconnect from a peer, or from all |
| `pbl_bt_link_client_ready()`, `pbl_bt_link_client_failed()` | A client that gates tells that its service is connected over a link, or could not be |
| `pbl_bt_link_set_busy()` | Keeps a link out of sniff mode, for as long as any client needs it |
| `pbl_bt_link_get_status()`, `pbl_bt_link_get_peers()` | Tell the state of the link to a peer, and the peers there are |
| `pbl_bt_link_is_discoverable()` | Tells whether peers can find the device |

The functions return 0 or a negative errno. A status or a reason in an event
is not an errno: it is 0 or a code of the Bluetooth host, a positive
`BLE_HS_*` of `host/ble_hs.h`, which also carries what the controller or the
peer said.

## Links

There are as many links as the host takes,
`CONFIG_NIMBLE_BLE_BREDR_MAX_CONNECTIONS`, one by default, each to another
peer. A link is told by the address of its peer: every event carries it, and
the functions take it. Each link has its own state, its own sniff mode and
its own sequence of attempts to get back to its peer.

A peer holds a place from its first page, or from the moment it connects,
until it has neither a link nor attempts left. When every place is taken, a
peer that connects, or that the application asks for, takes the place of one
the device only waits to try again; with every link up, connecting to
another peer is refused.

Of the clients there are, hands-free serves as many peers as the host has
hands-free services, and the phone book one at a time: the first whose link
gets encrypted while it serves none, and another one that is there once that
link ends.

## Peer

A peer that pairs gets a link key, which the key store of the host keeps.
Pairing over Classic is only taken while the device is discoverable, which
ends by itself `CONFIG_BT_LINK_DISCOVERABLE_TIMEOUT_S` seconds after
`pbl_bt_link_set_discoverable()` turned it on, two minutes by default, with
an event; the link key derived from a pairing over Low Energy needs no such
window.

With `CONFIG_NIMBLE_BLE_BREDR_SC`, on by default, a controller that has
Secure Connections uses them with the peers that also do: the pairing is with
P-256 and the link is encrypted with AES-CCM. Other peers pair and encrypt as
without it.

A peer that fails to authenticate, or says it has no key for the device, e.g.
one that forgot the device, is not gone back to by itself: pairing again is
for its user to start. The subsystem tells it with
`PBL_BT_LINK_EVENT_UNTRUSTED` and removes nothing: whoever answers at the
address of the peer can say its key is missing, so neither the link key, the
peer as the last one, nor what the clients keep of it goes. Deleting a bond
is for the application, which then also removes what its clients keep of the
peer. A failure of another kind, as a timeout or an encryption key that is
too short, counts as an attempt that failed when the device was getting back
to the peer, and the next one follows.

The device goes back to the peer it was last connected to: its address is
kept in a settings file each time a link gets encrypted, when it is not the
one already there, and so outlives a restart. At start that peer is the one
connected to, if the key store still has its link key; otherwise it is the
first peer the store has a link key of. A device bonded with several peers
then goes back to the one it was with, and any of them may connect by itself.

The device listens for peers that connect, and for peers that look for it
when it is discoverable, while the host can take another link. Once it has as
many as `CONFIG_NIMBLE_BLE_BREDR_MAX_CONNECTIONS` allows, one by default, no
peer could connect, so it stops listening, which is what an idle link would
otherwise spend most of its power on. It listens again when a link ends.

## Clients

A client registers a listener and follows the link. The device connects the
services of a peer only over the links it asked for: a peer that connects by
itself connects them itself.

| Event | When | A client |
| --- | --- | --- |
| `PBL_BT_LINK_EVENT_UP` | A peer connected | |
| `PBL_BT_LINK_EVENT_SERVICES` | The device asked for the link, or tries again over a link that stayed | Connects its service, which secures the link |
| `PBL_BT_LINK_EVENT_ENCRYPTED` | The link is encrypted, whoever asked for it | May use what needs no more than that |
| `PBL_BT_LINK_EVENT_UNTRUSTED` | The peer failed to authenticate, or has no key for the device | Nothing: what is kept of the peer stays |
| `PBL_BT_LINK_EVENT_DOWN` | The peer disconnected | Forgets the link |

A client may gate the getting back to a peer, by registering with `gates`
set: the sequence of attempts described below is then only over once the
client says its service is connected, with `pbl_bt_link_client_ready()`, and
`pbl_bt_link_client_failed()` counts as an attempt. If no
client gates, the subsystem secures the links it asked for itself, and the
sequence is over once the link is encrypted.

## Connection

A peer may connect by itself at any time. The subsystem also goes back to its
peer, with a sequence of attempts:

- At start: at once, and up to five times more, 5 s apart, as the peer may
  still hold the old connection.
- When the link is lost to a timeout, or the peer turns its radio off: after
  5 s, and up to twelve times more, after 5 s, 10 s, 20 s, 40 s and then every
  minute.
- When the peer ends the link: the same, starting after 10 s. A peer that
  turns its radio off may say no more than that it ended the link, and then
  not come back by itself once the radio is on again.

A sequence is only over once the service that gates it is connected. Until then, whatever fails counts as one attempt and the next one
follows after its delay: the peer does not answer the page, its service
cannot be connected, or the link goes again, for whatever reason. A link that
comes up does not give attempts back. At each attempt the peer is paged, or,
if the link is still there, only its service is connected. Peers do end the
link while the service is being set up, as when their own attempt to connect
crosses with that of the device.

| State | Is |
| --- | --- |
| Idle | No sequence |
| Waiting | The next attempt is due after its delay |
| Paging | The peer is being paged |
| Awaiting service | The link is up, and the service is not yet |

If the peer connects by itself meanwhile, the sequence waits for its service
too, and the attempt that was due does nothing. As a peer that ends the link
cannot be told from one that turned its radio off, a peer whose user
disconnected the device gets it back, until that user makes the peer forget
the device, or the attempts are refused and run out.
`pbl_bt_link_disconnect()` stops a sequence, and ends a link that a page
under way still brings. `pbl_bt_link_connect()` is one attempt by itself,
or one more of a sequence under way.

A link that carries nothing is put in sniff mode, in which the two devices
meet about twice a second: the peer usually asks for it, and the subsystem
does after 5 s if it has not. A peer that picks an interval under 62.5 ms is
asked again, a few times.

A client keeps the link active while it cannot wait, as during the audio of
a call or while a phone book is read, with `pbl_bt_link_set_busy()`. The
calls count, so each client asks and lets go for itself: the link is made
active if it was in sniff mode, a peer that puts it back is asked a few times
to leave it, and the 5 s start again once the last client let go. A link that
ends takes every such call back.

## Events

| Event | When |
| --- | --- |
| `PBL_BT_LINK_EVENT_CONNECTING` | The peer to go back to is being connected to, at start |
| `PBL_BT_LINK_EVENT_UP`, `_FAILED`, `_DOWN` | A peer connected, could not be connected to, disconnected |
| `PBL_BT_LINK_EVENT_SERVICES` | The clients are to connect their services |
| `PBL_BT_LINK_EVENT_ENCRYPTED` | The link is encrypted |
| `PBL_BT_LINK_EVENT_UNTRUSTED` | The peer failed to authenticate, or has no key for the device |
| `PBL_BT_LINK_EVENT_MODE` | The link went to sniff mode, or back to active |
| `PBL_BT_LINK_EVENT_DISCOVERABLE` | Whether peers can find the device changed, also when its time ran out |

The listeners get them in the order they were registered.

## Threads

The state of the links belongs to the thread of the Bluetooth host: the
events are all given there, and the functions, which may be called from any
thread, run there and wait for it. A listener may call them from an event.
The waits, before an attempt, before sniff mode is asked for and while the
device is discoverable, run on the system work queue and end on the host
thread too.

## What is kept

The address of the last peer, in the settings file `CONFIG_BT_LINK_FILE`,
until that peer is no longer trusted. The link keys are in the key store of
the host.

## Kconfig

| Option | Is |
| --- | --- |
| `CONFIG_BT_LINK` | The subsystem |
| `CONFIG_BT_LINK_FILE` | The file of the last peer, `/bt_link` by default |
| `CONFIG_BT_LINK_DISCOVERABLE_TIMEOUT_S` | How long the device stays discoverable, 120 s by default; 0 for until it is turned off |
| `CONFIG_BT_LINK_SHELL` | The shell commands, off by default |
| `CONFIG_BT_LINK_LOG_LEVEL` | The log level |

## Shell

With `CONFIG_BT_LINK_SHELL`:

| Command | Does |
| --- | --- |
| `bt link status` | Shows whether peers can find the device, and each peer with the state of its link |
| `bt link connect`, `bt link disconnect` | Connects to the peer to go back to, or disconnects from every peer |
| `bt link discoverable on`, `bt link discoverable off` | Lets peers find the device and pair over Classic, for a while, or stops it |

## Tests

`tests/unit/subsys/bluetooth/test_link.c` checks the links against a host that
takes two: which link an event is about, listening only while there is room,
going back to a peer that was lost, that ended the link or that does not
answer, while the other stays, who gets a place, a link that cannot be
encrypted, for either reason, the peer that is kept as the last one, sniff
mode link by link with the clients that hold it off, and the time the device
is discoverable for.
`tests/unit/subsys/bluetooth/test_link_reconnect.c` checks the sequences of
attempts by themselves: the delays and the number of attempts, and each order
in which a page, a link and a service may fail or come up.
`tests/unit/subsys/bluetooth/test_link_peer.c` checks which peer is gone back to:
the last one first, the first link key otherwise, across a restart.
