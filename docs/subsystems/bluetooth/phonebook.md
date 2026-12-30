# Phone book

`pbl/bluetooth/phonebook.h` (`BT_PHONEBOOK`) keeps a copy of the phone book
of a peer connected over Bluetooth Classic, read with the Phone Book Access
Profile, to find the name that goes with a number: at once, and also while
the peer is busy or away. It needs the [Classic link](link.md), NimBLE with
`NIMBLE_BLE_BREDR_PBAP_PCE`, and a file system.

| | |
| --- | --- |
| Directory | `subsys/bluetooth/phonebook` |
| Header | `pbl/bluetooth/phonebook.h` |
| Kconfig | `CONFIG_BT_PHONEBOOK` |
| API | {apidoc}`API reference <bluetooth_phonebook>` |

## Use

`pbl_bt_phonebook_init()` goes after the host and the Classic link are
initialized and the file system of the copy is mounted, before the host
starts. The subsystem is a client of the link: it connects to the phone book
of a peer as soon as the link to it is encrypted, whoever asked for the link,
and the peer may ask its user to allow it. If the peer refuses, as it does
while its user has not answered yet, it is asked again five times, after 2 s,
4 s, 8 s, 16 s and 30 s, and each time the link has its clients connect their
services. The host ends the connection with the link.

It serves one peer at a time: the first whose link gets encrypted while it
serves none, and, once that link ends, at once another one whose link is
encrypted. Each peer has its own copy, told by the address of the peer, and
there is room for two. While the peer is asked something, the subsystem keeps
its link out of sniff mode.

The copy of a peer stays until it is removed. An application that deletes the
bond with a peer removes its copy too, with `pbl_bt_phonebook_clear()`: the
contacts of a peer that was forgotten are not to stay on the device.

The functions return 0 or a negative errno. A status in an event is 0, a code
of the Bluetooth host if the host or the peer failed, a positive `BLE_HS_*`
of `host/ble_hs.h`, or a negative errno if the device did, as when a copy
could not be written.

| Function | Does |
| --- | --- |
| `pbl_bt_phonebook_disconnect()` | Disconnects from the phone book of the peer, until the next link |
| `pbl_bt_phonebook_sync()` | Reads the phone book, and copies it again if it changed |
| `pbl_bt_phonebook_pause()` | Holds syncs back, or lets them go on |
| `pbl_bt_phonebook_lookup()` | Gives the name that goes with a number, from the copy of a peer or of any, and can ask the peer if the copy does not have it |
| `pbl_bt_phonebook_clear()` | Removes the copy of a peer, or every copy |
| `pbl_bt_phonebook_entries()` | Asks the peer how many entries one of its phone books has: the contacts or a call history |
| `pbl_bt_phonebook_get_status()` | Tells whether it is connected, syncing or paused, the peer that is served and how many numbers its copy has |

## Syncs

Each time the phone book connects, the peer is asked how many entries it has.
They are all copied if that number changed, or if there is no copy of that
peer; otherwise the copy is up to date. A change that keeps the number, as a
contact that was edited, is not seen that way: `pbl_bt_phonebook_sync()`
tells it, as it reads the entries, and copies them only if they are not the
ones the copy was made from, so that a copy that is right is not written
again.

Of each entry only the name and the numbers are asked for, and read with the
[vCard library](../../libraries/vcard.md). A sync writes a new copy next to
the one there is, which stays in use until the new one is whole and is only
then removed. A sync that ends half way, because the peer or the link failed,
syncs were held back or the power went, leaves the copy there was as it was;
what came of the new one is dropped, and the next connection syncs again if
the number of entries is not that of the copy. Two peers that connect in turn
each find their copy, and nothing is written while neither changes. The copy
of a third peer takes the place of the older of the two.

The copy is written on the system work queue, not on the thread of the
Bluetooth host, which goes on with the rest meanwhile. The peer is asked for
its phone book a piece at a time, each once the one before is written, so it
sends no faster than the device stores. The end of a sync is told once the
copy is whole, or dropped: for a sync the end of the connection cut short,
that is after `PBL_BT_PHONEBOOK_EVENT_DISCONNECTED`.

A sync writes to the file system for seconds. `pbl_bt_phonebook_pause()` holds
syncs back while the device cannot stand that, as during the audio of a call:
one asked for meanwhile, also the one of a connection, starts when syncs are
let go on. A sync under way is stopped, without an event, and done again
then. A sync the application asked for always ends with an event, also if the
peer cannot be asked or goes meanwhile.

## Lookups

Numbers are kept as they are dialled, without spaces and the like. A number
of the copy is the one looked for if the two are equal, or if one is the
other with where it is dialled from in front: the code of a country after a
`+` or two zeros, with or without the zero national numbers start with, or
one digit in front of a national number. Seven digits at least have to be in
common, so numbers that only share their end, as two with another area code,
are not taken for each other; a code of the network, with `*` or `#`, is only
itself; what follows a pause is left out. An equal number goes before one
that only matches, and the last entry that has it before the others. A number
without a digit is not looked for.

`pbl_bt_phonebook_lookup()` takes the address of the peer whose contacts to
look in, as the one a call is on, or none for those of any peer, and answers
from the copy before it returns, going through the file once. If the copy
does not have the number it can ask the peer, which searches its own phone
book: only the peer given is asked, and only if it is the one that is served.
The answer comes as an event, once the peer is free, and says whether the
name came from the peer or, if a sync brought it meanwhile, from the copy. A
name of the peer comes as its given name and its family name, as those of the
copy. One number waits for the peer at a time.

## Events

The function given to `pbl_bt_phonebook_init()` gets the events, and so does
any listener added with `pbl_bt_phonebook_listener_register()`.

| Event | When |
| --- | --- |
| `PBL_BT_PHONEBOOK_EVENT_CONNECTED` | The phone book connected, over L2CAP or RFCOMM, or failed to, at each attempt |
| `PBL_BT_PHONEBOOK_EVENT_DISCONNECTED` | The phone book disconnected |
| `PBL_BT_PHONEBOOK_EVENT_UP_TO_DATE` | The peer has as many entries as when the copy was made, or the same ones if they were read |
| `PBL_BT_PHONEBOOK_EVENT_SYNC_DONE` | A sync ended: its status, the contacts and numbers kept, the numbers left out and how long it took; if it failed, the numbers of the copy that stays |
| `PBL_BT_PHONEBOOK_EVENT_LOOKUP` | The answer to a lookup that had to wait: the peer and the number asked about, the name if there is one, and where it came from |
| `PBL_BT_PHONEBOOK_EVENT_ENTRIES` | The number of entries asked for |

## Threads

The events are given on the thread of the Bluetooth host, where the phone
book of the peer is also driven: one request at a time, a lookup first, a
sync last. The functions may be called from any thread; what they ask of the
peer is handed to the host thread, where a sync also writes its copy. A
lookup reads the copy on the thread that asks.

## What is kept

Two files, named `CONFIG_BT_PHONEBOOK_FILE` with `.0` and `.1` at the end,
of `CONFIG_BT_PHONEBOOK_FILE_SIZE` bytes each. Each holds the copy of one
peer, or, while a sync lasts, the new copy of a peer next to its old one, so
the room for two is taken at times even with one peer.

A file starts with a header of bytes, the same on any device: what tells it
is a copy and of which version, the address of the peer, how many entries
the peer had, how many records follow, the digest of what the peer sent, and
a last byte written once all the rest is, without which the file is not a
copy. The records follow, one per number in the order they came, written a
block at a time: the length of the number and of the name, the number as it
is dialled, of up to 24 characters, and the name, of up to 40 bytes. A number
that several entries have is there for each. The default size, 32 KB, holds
500 to 1000 numbers depending on the names; the ones that do not fit are left
out and counted. A file that is not a whole copy is removed at start.

## Kconfig

| Option | Is |
| --- | --- |
| `CONFIG_BT_PHONEBOOK` | The subsystem |
| `CONFIG_BT_PHONEBOOK_FILE` | The start of the names of the two files of the copies, `/contacts` by default |
| `CONFIG_BT_PHONEBOOK_FILE_SIZE` | The size of each, 32768 bytes by default, 1 KB to 1 MB |
| `CONFIG_BT_PHONEBOOK_SHELL` | The shell commands, off by default |
| `CONFIG_BT_PHONEBOOK_LOG_LEVEL` | The log level. Names and numbers are not logged |

## Shell

With `CONFIG_BT_PHONEBOOK_SHELL`:

| Command | Does |
| --- | --- |
| `bt phonebook status` | Shows whether the phone book is connected, and the numbers kept |
| `bt phonebook sync` | Reads the phone book, and copies it again if it changed |
| `bt phonebook lookup <number>` | Finds the name of a number: printed if a copy has it, else the peer is asked; what has no digit is told as not a number |
| `bt phonebook clear` | Removes the copies |
| `bt phonebook entries [book]` | Asks how many entries a phone book has: `pb`, or a call history, `ich`, `och`, `mch` or `cch` |

What the peer answers later comes as an event, for the application to show.

## Tests

`tests/unit/subsys/bluetooth/test_phonebook.c` drives the subsystem against a
host and a file system made up for the test, whose files are written as flash
is: the syncs and when they are skipped, the ones cut short or refused and
the copy they leave, files that are not whole copies, two peers in turn, the
pause, the link kept active, a peer that refuses, the peer served once
another is gone, lookups in the copies and at the peer with what the peer
answers, numbers that only look alike, removing copies, and a phone book
bigger than the file.
