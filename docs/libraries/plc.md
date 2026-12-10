# Packet loss concealment

PLC makes up the speech of the packets that a stream loses on its way, so
that a lost packet is not heard as a click and a gap.

| | |
| --- | --- |
| Directory | `lib/plc` |
| Header | `pbl/plc/plc.h` |
| Kconfig | `CONFIG_PLC` |
| API | {apidoc}`API reference <plc>` |

## Feeding it

The concealment sits after the decoder, on 16-bit samples at 8 kHz to
16 kHz. Every packet goes through it: `pbl_plc_good()` with the samples of
one that came well, `pbl_plc_lost()` with the room for the samples of one
that did not, or that failed to decode. Packets may be of any size, and of
different sizes.

Nothing is delayed. Samples that came go out as they are, except the first
2.5 ms after a loss.

A decoder that keeps state between packets gets the first samples after a
loss wrong. The `rise` of the configuration is how many: the concealment
goes on for that long before the samples that came fade in. It is 0 for
samples that are right from the first.

## How it works

The last 30 ms that went out are kept. When a loss starts, the period of
the voice is looked for in them, between 2.5 ms and 15 ms, as the lag at
which the last 10 ms look most like what came before. That last period is
then repeated, its end made to lead back into its start, for as long as
the loss lasts: at full level for 10 ms, then turned down to silence at
60 ms. When samples come again, the repetition goes on for the rise, then
what it would have gone on with fades out over 2.5 ms as they fade in.

## Limits

- It is for speech. Other sounds are repeated at whatever period fits
  best.
- A loss longer than 60 ms ends in silence.
- What is made up drifts from what was lost as the loss gets longer.
- A decoder that keeps state between packets has its own trouble after a
  loss, which is kept out for the rise only.

## Cost

A concealment takes 2 KB. Each call moves the 30 ms kept, so samples are
better given a packet at a time than one by one. When a loss starts, the
period is looked for once: about 17000 multiply-adds at 16 kHz and 4600 at
8 kHz. A sample made up then takes a few operations.

## Tests

`tests/unit/lib/plc` drops one packet in twenty of a made-up voice, at 8 kHz
and 16 kHz and in packets of 24 to 500 samples. The level of what is made
up is within 2 dB of what was lost, and the output steps no more where a
loss starts or ends than the voice does from one sample to the next;
silence in place of the packets steps 1.3 to 3 times as much. With a rise,
samples that are far off right after a loss do not get through.
