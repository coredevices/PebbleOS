# Hands-free

`pbl/bluetooth/handsfree.h` (`BT_HANDSFREE`) takes the calls of a peer, as
the hands-free side of the Hands-Free Profile over Bluetooth Classic, with
their audio on a microphone and a speaker of the device. It needs the
[Classic link](link.md), NimBLE with `NIMBLE_BLE_BREDR_HFP_HF`, and the audio
class.

| | |
| --- | --- |
| Directory | `subsys/bluetooth/handsfree` |
| Header | `pbl/bluetooth/handsfree.h` |
| Kconfig | `CONFIG_BT_HANDSFREE` |
| API | {apidoc}`API reference <bluetooth_handsfree>` |

## Use

With the Classic link initialized, the application calls
`pbl_bt_handsfree_init()` with the audio devices, what their audio path asks
for and a function for the events, before the host starts. Connecting to the
peer and disconnecting from it is done with the link.

| Function | Does |
| --- | --- |
| `pbl_bt_handsfree_answer()`, `pbl_bt_handsfree_hangup()`, `pbl_bt_handsfree_dial()` | Answer the incoming call, reject it or end the one in course, place one, with a given peer or the one the commands go to |
| `pbl_bt_handsfree_set_volume()`, `pbl_bt_handsfree_set_mic_gain()` | Set the volume and the microphone gain, 0 to 15, and tell the peer |
| `pbl_bt_handsfree_set_audio()` | Takes the audio of the call of a peer, or gives it back to the peer |
| `pbl_bt_handsfree_set_aec()` | Turns the echo canceller on or off, with `CONFIG_BT_HANDSFREE_AEC` |
| `pbl_bt_handsfree_get_status()` | Tells, of a peer, whether the service and the audio are connected and the state of the call, and of the device the gains, the counters of the audio and the figures of the echo canceller |

The functions return 0 or a negative errno: `-ENOTCONN` without the peer or
its service, `-EBUSY` while the peer has too many commands to answer,
`-EALREADY` for audio that is here already, `-EINVAL` for what is not a
command, `-EIO` otherwise. A status in an event is 0, a code of the Bluetooth
host if the host or the peer failed, a positive `BLE_HS_*` of
`host/ble_hs.h`, or a negative errno if the device did, as when the
microphone or the speaker could not start.

## Link

The subsystem is a client of the [Classic link](link.md), which owns the
connection to the peer: taking it, going back to the peer, sniff mode and
pairing are described there. Hands-free connects its service when the link
asks its clients to, which is over the links the device asked for; a peer
that connects by itself connects the service itself. It gates the getting
back to a peer: the attempts go on until the hands-free service is
connected, and a service that cannot be connected counts as one. While the
audio of a call is here, it keeps the link out of sniff mode.

It serves as many peers at a time as the host has hands-free services
(`CONFIG_NIMBLE_BLE_BREDR_HFP_HF_MAX_CONNECTIONS`, one unless set), and tells
the link of a peer beyond them that its service could not be connected. Each
event comes with the address of the peer it is about. A command, as the
status, takes the address of the peer it is for. Without one it goes to one
of them:

1. the peer whose call has its audio here;
2. else the peer they went to before, while it has a call;
3. else the first peer that has a call;
4. else a peer whose service is connected.

Answering without an address makes one exception: a peer whose call rings
goes first, as that is the call there is to answer. With a call on one peer
and another one ringing, hanging up without an address ends the first, and
the second is rejected by its address.

The audio of one call is here at a time: the host has one audio connection,
and a peer that asks for it meanwhile is refused.

## Calls

Once the hands-free service is connected, the peer tells its indicators as
they change, which come as events, and the subsystem makes the state of the
call out of them: idle, incoming, outgoing or active. An incoming call rings
every few seconds, and peers that know who calls tell the number, and
whether it is an international one, with each ring. A peer may play its ring
tone over the audio of the call, which it tells when its service connects and
when that changes: the device then need not ring by itself.

Each command the application sends a peer is answered with one event, in the
order they were sent. A command the peer refuses may come with the reason, a
code of the extended errors of the profile. One the peer does not answer in
time is told as such, and the service stays connected. What the subsystem
tells the peer by itself, as not to cancel echo, gives the application no
event. Taking the audio or giving it back is not such a command: the audio
events tell how it went.

With the [phone book](phonebook.md) built in, the subsystem holds its syncs
back while the audio of a call is here, and looks up who calls among the
contacts of the peer the call is on: the name comes with the number if the
copy has it, and in an event of its own later if that peer had to be asked.
The number is looked up once per call, and the rings after the first say so.

## Audio

The peer picks the codec of each call: narrowband speech, 16-bit samples at
8 kHz that the controller codes, or wideband speech at 16 kHz, whose frames
the subsystem codes and decodes itself. When the audio connects, the
microphone and the speaker are started at that rate, and stopped when it
disconnects.

The samples go between the synchronous connection and the two streams
through queues, on the thread of the controller transport: each packet from
the peer is played, and answered with as many samples of the microphone.

- With `CONFIG_BT_HANDSFREE_PLC`, what is lost on the way is made up by the
  [packet loss concealment library](../../libraries/plc.md). Without it, a
  lost packet is played as silence, and the counter of what was made up is
  not there.
- With `CONFIG_BT_HANDSFREE_AEC`, the
  [acoustic echo canceller library](../../libraries/aec.md) takes what
  the speaker plays out of the microphone. It is given the samples of each
  period the speaker plays, at the pace the microphone captures. The delay
  and the span of the echo depend on the audio path, and are part of the
  configuration. While the canceller is on, the peer is told not to cancel
  echo or reduce noise itself. Without the option the microphone is sent as
  it is, the peer is left to cancel the echo, and the configuration, the
  status and the API have nothing of the canceller.
- The speaker and the microphone each have a gain of the profile, 0 to 15,
  that either side may set and tells the other. At 15 the speaker is at its
  highest gain less `speaker_headroom_mdb`, and the microphone at
  `mic_gain_mdb`; each step under it takes `volume_step_mdb` off. Both start
  at 15, and the peer is told them each time its service connects. The two
  devices are set to their gains each time the audio of a call starts, and
  while it is here: between calls they may serve others, at other gains.

The event that tells the audio is here comes before the streams start, which
is the time for the application to give the speaker the power it needs, or to
refuse audio it has no use for, as that of a call taken on the peer: audio
given back from that event starts neither stream, holds nothing, and the
event that the audio is gone follows. If
the microphone or the speaker then fails to start, an event tells so and the
audio is given back to the peer, which carries on with the call itself: the
link may sleep and the phone book sync again at once, and the event that the
audio is gone follows.

## Events

| Event | When |
| --- | --- |
| `PBL_BT_HANDSFREE_EVENT_SERVICE_CONNECTED`, `_SERVICE_FAILED`, `_SERVICE_DISCONNECTED` | The hands-free service of the peer connected, could not be connected, disconnected |
| `PBL_BT_HANDSFREE_EVENT_INDICATOR` | The peer told an indicator: service, call, call setup, calls held, signal, roaming, battery |
| `PBL_BT_HANDSFREE_EVENT_CALL` | The state of the call changed |
| `PBL_BT_HANDSFREE_EVENT_RING` | The incoming call rings |
| `PBL_BT_HANDSFREE_EVENT_CALLER` | The number of who calls and its kind, with the name if it is known, at each ring |
| `PBL_BT_HANDSFREE_EVENT_CALLER_NAME` | The name of who calls, which the peer gave when asked |
| `PBL_BT_HANDSFREE_EVENT_AUDIO_CONNECTED`, `_AUDIO_FAILED`, `_AUDIO_DISCONNECTED` | The audio of the call is here, with its codec, could not be had or played, is gone |
| `PBL_BT_HANDSFREE_EVENT_VOLUME`, `_MIC_GAIN` | The peer set the volume, or the microphone gain |
| `PBL_BT_HANDSFREE_EVENT_INBAND_RING` | Whether the peer plays its ring tone over the audio |
| `PBL_BT_HANDSFREE_EVENT_COMMAND` | A command of the application was accepted, refused, with the reason if the peer gave one, not answered in time, or could not be sent |

## Threads

The events are given on the thread of the Bluetooth host, where the state of
the peers is kept. The functions may be called from any thread, also from an
event: they run on that thread and wait for it. The audio runs on the thread of the controller transport and in
the interrupts of the two streams, with nothing but queues of one writer and
one reader in between.

## What is kept

Nothing by itself: the link keys are in the key store of the host, the last
peer in the file of the link, and the contacts in the file of the phone book.

## Kconfig

| Option | Is |
| --- | --- |
| `CONFIG_BT_HANDSFREE` | The subsystem |
| `CONFIG_BT_HANDSFREE_AEC` | The echo canceller, off by default: 16 KB of RAM, and a floating-point unit |
| `CONFIG_BT_HANDSFREE_PLC` | The packet loss concealment, off by default |
| `CONFIG_BT_HANDSFREE_SHELL` | The shell commands, off by default |
| `CONFIG_BT_HANDSFREE_LOG_LEVEL` | The log level. Numbers and names are not logged |

Wideband speech also needs `NIMBLE_BLE_BREDR_HFP_HF_WBS`.

## Shell

With `CONFIG_BT_HANDSFREE_SHELL`:

| Command | Does |
| --- | --- |
| `bt hfp status [address]` | Shows the peer, its connections and its call, the counters of the audio, the figures of the echo canceller if it is built, the two gains and whether the peer rings over the audio, and the phone book if it is built |
| `bt hfp answer [address]`, `bt hfp hangup [address]`, `bt hfp dial <number> [address]` | Drive the calls |
| `bt hfp volume <0-15>`, `bt hfp mic <0-15>` | Set the volume, or the microphone gain |
| `bt hfp audio on [address]`, `bt hfp audio off [address]` | Takes the audio of the call, or gives it back |
| `bt hfp echo on`, `bt hfp echo off` | Turns the echo canceller on or off, with `CONFIG_BT_HANDSFREE_AEC` |

The address is that of the peer the command is for, as `bt link status`
prints it; without one the command goes as described above.

A few more check the audio without anyone talking, and take 8 KB of RAM:

| Command | Does |
| --- | --- |
| `bt hfp tone <Hz>` | Sends a tone in place of the microphone, 0 to stop |
| `bt hfp beep <Hz>` | Plays a tone on the speaker, 0 to stop |
| `bt hfp keep received`, `bt hfp keep mic` | Keeps half a second of what the peer sends, or of what the microphone captures |
| `bt hfp dump` | Prints what was kept |
| `bt hfp gain mic <dB>`, `bt hfp gain speaker <dB>` | Sets a gain |

## Tests

`tests/unit/subsys/bluetooth/test_handsfree.c` drives the subsystem against a
host, a link, a phone book and an audio path made up for the test, with two
peers: the service and its failures, which peer an event is about and which
one a command goes to, with and without its address, what the host refuses
and what became of a command, the commands of the subsystem itself, the two
gains, who calls, from the copy or from the peer later, what the audio holds
while it is here, audio that cannot be had or played, and audio that is
refused.
