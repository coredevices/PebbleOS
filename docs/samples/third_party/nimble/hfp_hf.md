# NimBLE: hands-free calls

This sample takes the calls of a phone, as the Hands-Free side of the
Hands-Free Profile over Bluetooth Classic, while it advertises and accepts
connections over Low Energy: it needs a dual-mode controller, and a microphone
and a speaker for the audio of the call.

A phone pairs with it over Low Energy. The pairing uses Secure Connections and
asks for the Classic link key to be derived from its keys, so the phone then
connects over Classic and starts the hands-free service without pairing
again. Phones find the sample over Low Energy for two minutes after it
starts, and for two more after `pairing on`; the rest of the time it only
advertises for the phones that know it. The sample is connectable over
Classic, but phones do not find it there: `bt link discoverable on` lets
them for two minutes, to pair over Classic instead.

The sample is a thin layer over three subsystems. The
[Classic link subsystem](../../../subsystems/bluetooth/link.md) keeps the
connection to the phone, and goes back to the phone it was last with. The
[hands-free subsystem](../../../subsystems/bluetooth/handsfree.md) follows
the calls of the phone and carries their audio between the phone and the
microphone and speaker of the board, with its echo canceller and its packet
loss concealment enabled. The
[phone book subsystem](../../../subsystems/bluetooth/phonebook.md) keeps a
copy of the contacts of the phone, so that the name of who calls is found at
once. What is left to the sample is the host and its key store, the file
system, advertising and pairing over Low Energy, and printing what the
subsystems tell.

The calls are driven from the shell, with the commands of the three
subsystems:

| Command | Does |
| --- | --- |
| `bt hfp answer [address]` | Answers the incoming call |
| `bt hfp hangup [address]` | Rejects the incoming call, or ends the one in course |
| `bt hfp dial <number> [address]` | Places a call |
| `bt hfp volume <0-15>`, `bt hfp mic <0-15>` | Set the speaker gain, or the microphone gain, and tell the phone |
| `bt hfp audio on [address]`, `bt hfp audio off [address]` | Takes the audio of the call, or gives it back to the phone |
| `bt hfp status [address]` | Shows the connections, the call and the counters of the audio |
| `bt link connect`, `bt link disconnect` | Connects to the phone it was last with, or disconnects from it |
| `bt link discoverable on`, `bt link discoverable off` | Lets phones find the device and pair with it over Classic, for two minutes, or stops it |
| `bt link status` | Shows the link and the phone |
| `bt phonebook entries [book]` | Shows how many entries a phone book of the phone has: its contacts, `pb`, or a call history, `ich`, `och`, `mch` or `cch` |
| `bt phonebook lookup <number>` | Finds the contact of a number |
| `bt phonebook sync` | Copies the contacts of the phone again |
| `bt phonebook clear` | Removes the copies of the contacts |
| `pairing on`, `pairing off` | Lets phones find the device over Low Energy, for two minutes, or stops it |
| `pairing confirm`, `pairing reject` | Answers a pairing over Classic that asks to compare a passkey |
| `pairing forget` | Disconnects, and forgets every phone and what is kept of them |

With two phones connected, the address of one, as `bt link status` prints it,
tells which one a call command is for.

Once the link to the phone is encrypted the phone book of the phone is
connected too, which the phone may ask its user to allow. The contacts are
copied when their count changed, or when there is no copy of that phone; a
sync waits for the audio of a call to end, and the sample prints how many
contacts and numbers were stored. When a call comes in, or with
`bt phonebook lookup`, the name is looked for in the copy first, and printed
as `contact "Name"`; if it is not there the phone is asked, and what it
answers is printed as `contact "Name" (phone)`.

The phone picks the codec of each call, narrowband or wideband speech. The
speaker is right next to the microphone, so the caller would hear themselves
back: the echo canceller of the hands-free subsystem takes what the speaker
plays out of the microphone, and the sample tells it where the audio path of
the board puts the echo, a little over 20 ms after the samples are played and
for less than 10 ms. It also keeps the speaker below the level where it distorts, and the
microphone gain below the one where the speaker saturates it. `bt hfp echo off`
sends the microphone as it is, to compare, and `bt hfp status` shows how much
the canceller takes out.

A few more commands check the audio without anyone talking: `bt hfp tone <Hz>`
sends a tone in place of the microphone, `bt hfp beep <Hz>` plays one on the
speaker, `bt hfp keep received` and `bt hfp keep mic` keep half a second of what the
phone sends or of what the microphone captures, which `bt hfp dump` prints, and
`bt hfp gain` sets the gain of the speaker or of the microphone.

If the phone goes out of range, or turns its radio off, the device tries to
get back to it, a dozen times and further and further apart, until the
hands-free service is connected again; the phone may also come back by
itself. A connection that carries nothing is put in sniff
mode, so that the radio rests in between.

Bonds, link keys and the contacts are kept in a small file system on the
flash, so they outlive a reset, and so does the address of the phone the
device was last with: the device then connects to that phone, without pairing
again.

## Security

The sample is made to be tried, not to be shipped: it pairs with any phone
that asks, with no action of a user.

- It has no input and no output, so its pairings are not authenticated: the
  links are encrypted, but nothing tells the phone that pairs from another
  device that answers in its place. With an input and output capability set
  for the host, the sample does not confirm the passkey of a pairing over
  Classic by itself any more: it prints it, and waits for `pairing confirm`
  or `pairing reject`.
- It always advertises over Low Energy. Phones only find it for two minutes
  after a start or after `pairing on`, but one that knows its address may
  connect, and pair, at any time. Over Classic, pairing is only taken while
  the device is discoverable.
- A phone that is bonded and pairs again replaces its bond, and the copy of
  its contacts is removed with the old one.
- Whoever pairs gets the calls of nobody, but is given a microphone: the
  sample takes the audio of whatever call the phone that connects routes to
  it.

A product decides who pairs: it declares what it has to show and to enter,
so that pairings are authenticated by a passkey its user compares or types;
it only takes a pairing in a window its user opens, by pressing a button or
from a menu, and refuses it the rest of the time, also from a phone that
connects without having looked for the device; it asks its user before a
bonded phone pairs again; and it removes the bond, the link key and the
contacts of a phone its user forgets.

```{pebbleos-sample}
:path: samples/third_party/nimble/hfp_hf
:sources: src/main.c prj.conf
:output:
```
