# Acoustic echo canceller

AEC takes what a speaker plays out of what a microphone next to it
captures, so that whoever is at the other end of a call does not hear
themselves back.

| | |
| --- | --- |
| Directory | `lib/aec` |
| Header | `pbl/aec/aec.h` |
| Kconfig | `CONFIG_AEC` |
| API | {apidoc}`API reference <aec>` |

## Feeding it

`pbl_aec_process()` takes two streams of 16-bit samples at the same rate,
8 kHz or 16 kHz: the reference, which is what is given to the speaker, and
the microphone, which it cleans in place. The two are aligned sample by
sample: `ref[i]` is given to the speaker at the instant `mic[i]` is
captured. An application gets that by queueing each period it writes to the
speaker, and taking as many samples from the queue as it reads from the
microphone. Any number of samples may be given at once; the result does not
depend on how they are split.

The echo of a sample is not captured at once: the speaker and microphone
streams hold samples for some time, and sound takes a little more. The
echo then lasts for a while, as the case of the device and the room ring.
The configuration says where to look:

| Field | Is |
| --- | --- |
| `rate` | Sample rate, up to 16 kHz |
| `delay_ms` | How late the canceller gets the reference, up to 32 ms: a little less than the time between a sample being given to the speaker and the first of its echo being captured |
| `span_ms` | How long the canceller looks from there, 1 to 32 ms: the slack left in the delay, and how long the echo lasts |

An echo that starts before the delay, or after the delay and the span, is
not cancelled at all. `pbl_aec_delay()` tells where the strongest echo
turned out to be, in samples from the reference: it should be a little
over the delay, early in the span. The delay depends on the audio path
only, so it is measured once for a device.

The microphone comes out `PBL_AEC_LATENCY` samples late, 128.
`pbl_aec_reset()` forgets what was learned, with the same configuration;
`pbl_aec_init()` again changes the configuration.

## How it works

An adaptive filter (NLMS) learns the path from the reference to the
microphone, and takes its estimate of the echo out of the microphone. Both
streams are first levelled, as speech has most of its energy at the bottom,
which slows the learning down. Two filters run: one adapts all the time,
also while someone talks at the device, which misleads it; the other does
the work, and takes over the first whenever that one left less of the
microphone for a while. The adapting one starts again from the working one
when it goes astray.

A linear filter leaves what the speaker distorts, and some echo. The second
stage works on that in frames of 128 samples, half of them new, frequency
by frequency: wherever the echo the filter expects says that most of what
is left is echo, it is turned down, by up to 26 dB. How much of the
expected echo the filter leaves behind is learned while only the speaker
is heard.

## What it reports

`pbl_aec_attenuation_db()` tells how much weaker the microphone comes out
than it went in while the speaker plays, over the last second or so, and
`pbl_aec_filter_attenuation_db()` the share of it that the filter gives by
itself. With a speaker that distorts, the second is well under the first.
Both count whatever else the microphone captures as echo, so they only
mean something while nobody talks at the device.

## Limits

- It learns from the speech it is given: the first second or so of echo
  goes through.
- While someone talks at the device over the echo, they come out weaker,
  the more so the stronger the echo is next to them.
- A change in the path, as a hand over the speaker, lets echo through
  until it is learned again, a second or two.
- Samples that clip at the microphone cannot be cancelled: the speaker
  level and the microphone gain have to leave room.
- It is tuned for speech at 8 kHz and 16 kHz.

## Cost

A canceller takes 15.7 KB, of single-precision floats mostly, and nothing
on the heap. It needs a floating-point unit: `CONFIG_AEC` depends on
`CPU_HAS_FPU`.

For each sample, each of the two filters multiplies and adds once per tap
to estimate the echo, and the adapting one once more per tap to learn: 3
operations per tap, and there are `span_ms * rate / 1000` taps. Every 64
samples the second stage runs three transforms of 128 points, 448
butterflies of 4 multiplications each, which with the windows and the
gains comes to about 100 multiplications per sample.

| Rate | Span | Taps | Multiply-adds per sample | Per second |
| --- | --- | --- | --- | --- |
| 8 kHz | 32 ms | 256 | 870 | 7 million |
| 16 kHz | 32 ms | 512 | 1640 | 26 million |
| 16 kHz | 16 ms | 256 | 870 | 14 million |
| 16 kHz | 10 ms | 160 | 580 | 9 million |

The taps are nearly all of it, so the span is what to keep short: no longer
than the echo lasts, with the delay set so that the echo starts early in it.
On a small device, where the speaker is next to the microphone, the echo
lasts a few ms.

## Tests

`tests/unit/lib/aec` plays a made-up voice through a made-up echo path: a delay
of 25 ms, 10 ms of decaying taps, and a speaker that gives a tenth less at
a quarter of full scale. Once learned, the echo comes out 36 dB weaker
with a linear path and 34 dB with the distorting one, of which the filter
gives 21 dB. A voice at the device alone goes through unchanged, and one
as loud as the echo, over it, comes out 4.5 dB weaker, with what is left of
the echo 9 dB under where it was. After a change of the path the echo is
taken out again within two seconds.
