# HD 5450 HDMI audio: format round and two real files

Date: 2026-12-02

Machine: the i5-4570 (W9QI5A83), HD 5450 (Cedar 1002:68F9) on the ati
driver from [the driver record](2026-12-02-hd5450-hdmi-audio-from-the-driver.md)
(boot 313, `DisplayAudio=on dig3 0671x02ED ddc3`, desktop 800x600x16),
WDMHDA 26D on 1002:AA68, HDMI into the MS2109 USB capture (534D:2109) on
the OBS machine. Build 8287f738-dirty. Scripts, logs and the stream
samples are in
[the probe folder](../probe/2026-12-02-hd5450-hdmi-audio-formats-w9qi5a83/).

## Result

Every format played, at the right length, through Sound Recorder, Media
Player (MCI) and Windows Media Player 6.4 (MP3 through DirectShow's
L3CODECX.AX, already on the guest; no codec installed). Rates the HDMI
sink advertises reach it unchanged; 11025 and 22050 Hz go through the
Windows mixer's resampler and come out 0.7 % sharp. Both channels reach
the sink. The capture dongle mixes them to mono, so left/right placement
could not be checked.

## The format set

Nine 6 s tones, amplitude 0.4, each at its own frequency (`make_wavs.py`).
`V9XRNHD` read the HD Audio output stream's format register while each
played (`sample-format.ps1`):

| File | Format | Tone | Stream format | Measured, Sound Recorder | Media Player |
| --- | --- | --- | --- | --- | --- |
| F01M0811 | 11025 Hz 8-bit mono | 500 | 0011h (48 kHz) | 503.50 Hz, 6 s, quiet | 503.50, 6.1 s |
| F02S0822 | 22050 Hz 8-bit stereo | 600 | 0011h (48 kHz) | 604.00, 6.0 s | 604.00, 6.0 s |
| F03M1622 | 22050 Hz 16-bit mono | 700 | 0011h (48 kHz) | 704.75, 6.0 s | 704.75, 6.0 s |
| F04S1632 | 32000 Hz 16-bit stereo | 800 | 0A11h (32 kHz) | 800.00, 6.1 s | 800.00, 6.1 s |
| F05S1644 | 44100 Hz 16-bit stereo | 900 | 4011h (44.1 kHz) | 900.00, 6.0 s | 900.00, 6.1 s |
| F06S1648 | 48000 Hz 16-bit stereo | 1000 | 0011h (48 kHz) | 1000.00, 6.1 s | 1000.00, 6.1 s |
| F07M1644 | 44100 Hz 16-bit mono | 1100 | 4011h (44.1 kHz) | 1100.00, 6.1 s | 1100.00, 6.1 s |
| F08LR44 | 44100 Hz 16-bit, L 1200 / R 1500 | both | not sampled | both tones, equal | both tones, equal |
| F09S0844 | 44100 Hz 8-bit stereo | 1300 | 4011h (44.1 kHz) | 1300.00, 6.1 s | 1300.00, 6.1 s |

All streams are 16-bit stereo on the link (low byte 11h). 32, 44.1 and
48 kHz go out at their own rate and their pitch is exact to the 0.25 Hz
step of the scan. 11025 and 22050 Hz are converted to 48 kHz before the
codec (the HDMI codec does not offer those rates) and come out +0.67 to
+0.70 % sharp, the same through both players. That conversion is the
Windows mixer's, in software before the DMA buffer: nothing in the
display driver or the link sees the source rate. It is recorded, not
chased.

## What the capture can and cannot show

- **Mono.** `ffprobe` reports the recording as stereo, but the two
  channels are sample-identical in every capture. The dongle is an
  MS2109, whose audio is a mono mix. F08 (different tone per channel)
  shows both tones at equal level in both captured channels, which says
  both channels arrive, not where.
- **Level is not a measurement.** The same file captured at very
  different, but steady, levels from one play to the next (F03 at 4802
  RMS in round 1 and 209 in round 2; F01 at 250 and 3093). The level is
  fixed for the length of a play and changes between plays. That fits a
  mono mix of two channels whose relative phase is set when the stream
  starts. It was not investigated further: a capture with real stereo is
  needed for that, and the link carries the samples either way.
- Pitch and duration do not depend on the mix and are reliable.

## Two real files

`hindrance-of-a-fish.wav` (pdx-cs-sound/wavs, 44.1 kHz 16-bit stereo,
88.5 s) in Media Player, then `snippet.mp3` (earsense.org, 128 kbit/s
44.1 kHz stereo, 59.8 s) in Windows Media Player 6.4, both ending by
`/close`. Both streams ran at 4011h (44.1 kHz). `compare.py` aligned the
capture with each source at 8 kHz and correlated it 1 s at a time:

| File | Correlation, median / min | Lag drift | Gaps |
| --- | --- | --- | --- |
| FISH.WAV vs (L+R) | 0.948 / 0.840 | 0 samples over 87 s | none |
| SNIPPET.MP3 vs (L+R) | 0.784 / 0.614 | within +-3 samples over 58 s | none |
| SNIPPET.MP3 vs L only | 0.319 | | |
| SNIPPET.MP3 vs R only | 0.253 | | |

No drift means the playback rate is right; no block fell to silence,
so there were no dropouts. The MP3 correlates lower because it is wide
stereo (its L/R correlation is 0.245, the WAV's 0.886) and the capture's
mono mix is where the round above found phase-dependent loss; it matches
the L+R mix far better than either channel alone, which again says both
channels arrive.

## Incidental

The first Media Player run stopped every instance on "Media Player
settings have been changed by another program"; clicking Yes once fixed
it for later runs. Those plays were discarded.

## Open

- Left/right placement on HDMI, with a stereo-capable capture.
- The 11025/22050 Hz pitch offset, if a game is ever found to depend on
  it: it is the Windows mixer's, not ours.
