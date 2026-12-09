# `pbl emulator`

Interact with the emulator {doc}`run` is running: QEMU on a `qemu_*` board,
or the {doc}`native simulator <../development/emulation/native_simulator>`
on a `native_*` one. Each action is a subcommand.

On QEMU, screenshots go through the socket monitor and touches through the
QMP socket, on the emulated touch controller's input path. The native
simulator has neither: both go over the Pebble protocol, in a session on its
console port, to the firmware's screenshot and remote input endpoints. That
port serves one client at a time, so they fail there while {doc}`feed`
holds it.

## Screenshots

```shell
pbl emulator screenshot                       # build/screenshot.png
pbl emulator screenshot --output /tmp/foo.png
```

```{pbl-command} emulator screenshot
```

## Touch

On touch-capable boards, tap or swipe the screen. Coordinates are screen
pixels. A tap is a finger down then up; a swipe moves the finger from the
first point to the second through intermediate steps, so drag gestures are
seen as continuous.

```shell
pbl emulator touch 130 130
pbl emulator swipe 130 220 130 40                  # swipe up
pbl emulator swipe 130 220 130 40 --duration 0.4
```

```{pbl-command} emulator touch
```

```{pbl-command} emulator swipe
```

## Microphone

Play audio into the emulator's microphone, which captures silence
otherwise: a tone, white noise, a WAV file (any rate and channel count is
converted) or your computer's microphone. Audio only goes in while something
captures, dictation or an app, so start it before or while it listens.

```shell
pbl emulator mic                              # a 440 Hz tone until Ctrl-C
pbl emulator mic --tone 1000 --duration 5
pbl emulator mic --file speech.wav --loop
pbl emulator mic --live                       # needs the sounddevice package
```

The audio goes over the port of the serial protocol that drives the emulated
hardware, which serves one host client at a time: it cannot play while the
`pebble` tool is connected.

```{pbl-command} emulator mic
```
