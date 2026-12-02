# HD 5450 in the i5-4570: silent under the VBIOS, HDMI audio working once the display side is set up

The file name records where the day started (WDMHDA 26D silent); the
last sections record the working result.

Date: 2026-12-02

Machine: the i5-4570 (W9QI5A83, 10.0.1.254), with Michael's HD 5450
(Cedar `1002:68F9`, subsys `1458:21E2`; audio function `1002:AA68`)
fitted, boots 304-307. Display on
Windows' "Standard PCI Graphics Adapter (VGA)" at 640x480 (no Velocity9x
driver on this card here): every mode set is the VBIOS's. Output into
the USB HDMI capture (`534D:2109`) that OBS records; which of the card's
connectors feeds it was not checked. Plan:
[display-audio-hdmi-dp.md](../plans/display-audio-hdmi-dp.md), Phase 0.

## What ran

1. Drew Hoffman's WDMHDA 26D test build
   ([velocity9x#38](https://github.com/michaeldale/velocity9x/issues/38),
   2026-12-02 05:06 UTC; `HDA.sys` 164,146 bytes, MD5
   `2151c1a7d7e212ff887d085fe9ecc7ad`, the checked build). 26D sends the
   AMD channel-map verbs only to codec `1002AA01` with revision byte
   >= 3, as Linux does; whether the Evergreen codec qualifies was not
   read.
2. Install without a wizard: `HDA.INF` copied to
   `C:\WINDOWS\INF\WDMHDA.INF`, `HDA.SYS` to the setup source
   `C:\WINCD\`, the AA68 devnode's `ConfigFlags` (40h, failed install)
   deleted, then `reset`. Windows installed it silently as "HD Audio
   Controller (WDM)" (`MEDIA\0010`, generic `PCI\CC_0403` match); a
   Volume Control window opened; `wdmaud.drv<0010>` is the only wave
   device. One more `reset` (boot 307) as the README asks. Clearing the
   flag alone (boot 305) did not install anything: Windows set 40h again.
   The HD 4600's own audio functions (`8086:0C0C`, `8086:8C20`) stay
   uninstalled.
3. A 10 s, 1 kHz, 48 kHz 16-bit stereo tone (`C:\V9XDIAG\TONE10S.WAV`,
   amplitude 12,000) played in Sound Recorder while OBS recorded
   (`Y:/MWD/videos/obs/2026-12-02 17-24-03.mkv`). Sound Recorder reached
   10.00 s, so the stream ran. OBS's "Audio Input Capture" was unmuted
   for the run and muted again after; "Video Capture Device" and
   "Mic/Aux" were already unmuted, "Desktop Audio" muted.

## Result

The recording's audio, measured per half second with a 1 kHz Goertzel
filter: 0.1-18.9 throughout, the same as the noise before and after
playback (peaks with the room noise, never a steady tone). A tone passed
at unity gain would read several thousand. **Silent.**

An earlier attempt (`17-23-01.mkv`) launched Sound Recorder with
`/play /close` through the agent; no window appeared and nothing played,
so it is not a result.

## What this does and does not show

- It agrees with hypothesis 1 of
  [the issue](../issues/2026-12-01-github-38-display-audio-packets.md):
  the VBIOS mode set on DCE4 leaves no audio reaching the sink.
- It is not proof yet. Not checked: that the capture passes HDMI audio at
  all (no positive control), that the cable is HDMI from the card's
  HDMI connector (DVI or VGA carry none), and the DCE4 registers
  themselves (`AFMT_*`, `HDMI_CONTROL`'s HDMI/DVI mode, the audio DTO).
- Next: a read-only DCE4 display-audio dump (the `V9XRNAU` pattern, with
  Linux `radeon/evergreen_hdmi.c` offsets), the codec's revision through
  the immediate command interface, and a positive control for the
  capture's audio.

Michael, the same day: the card's HDMI connector, an HDMI cable, into the
HDMI-to-USB capture. So the link can carry audio.

## Read-only probes (boot 307)

`V9XEGMM /audio` (new mode of the Evergreen register probe,
`tools/diag/evergreen_mmio_probe*`): the audio DTOs, the azalia pin
registers DCE4 keeps as plain MMIO, and all six DIG encoders' HDMI, AFMT
and DP secondary-stream registers, read twice, nothing written. INIs in
[docs/probe/2026-12-02-hd5450-audio-w9qi5a83/](../probe/2026-12-02-hd5450-audio-w9qi5a83/).

- **The encoder driving the screen is DIG3**: `DIG_FE_CNTL` 01002100h
  (symbol clock on, CRTC0), the only front end with its clock on; CRTC0
  is the only controller enabled.
- **Its HDMI packet engine sends nothing**: `HDMI_INFOFRAME_CONTROL0` 0
  (no AVI, no audio infoframe), `HDMI_VBI_PACKET_CONTROL` 0 (no null or
  GC packets), `HDMI_ACR_PACKET_CONTROL` 00010000h (no ACR send),
  `AFMT_AUDIO_PACKET_CONTROL` 04000800h (`AUDIO_SAMPLE_SEND` clear),
  `AFMT_STATUS` 10000000h (`AZ_FORMAT_WTRIG`: a format was set by the
  audio driver, `AUDIO_ENABLE` clear). With no infoframes at all the link
  is most likely in DVI-style TMDS with no data islands: hypothesis 2
  of the issue, unconfirmed because the encoder-mode field this probe
  decodes (`DIG_BE_CNTL`, Linux's NI_ name) reads 0 on every encoder and
  is probably not DCE4's.
- **No audio clock**: `DCCG_AUDIO_DTO_SOURCE` 10h (DTO1 selected),
  DTO0 phase 0 / module 1, DTO1 phase and module 0.
- **The codec pin is told nothing**: `AZ_..._CHANNEL_SPEAKER` 0 (no
  HDMI or DP connection, no speakers), the LPCM descriptor 07010701h
  (not an ELD from the TV's EDID; looks like a reset value),
  `AZ_HOT_PLUG_CONTROL` F0h.
- A second run while Sound Recorder played the 60 s tone read the same
  values, byte for byte.

`V9XRNHD` (the DMA sampler, now also accepting `1002:AA68`) during the
60 s tone: stream 0 ran with format 11h (48 kHz, 16-bit, stereo), the
BDL WDMHDA builds (73 entries, 128 KiB), and its position advanced about
20,000 bytes per 250 ms sample, roughly 80 KB/s against the 192 KB/s
48 kHz stereo needs; it stopped after ten samples (~2.5 s), and Sound
Recorder showed 60.00 s about five seconds after Play. The controller's
wall clock (`WALCLK`) advanced about 155 million counts per 250 ms,
which does not fit its 24 MHz specification, so time here is taken from
the host's `Sleep`, not from it. On the Cezanne the same sampler read
exactly 192,000 B/s. So on this card **the HD Audio side does not stream
normally either**: the silence has two causes in series until one is
fixed.

## Linux's DCE4 enable, written (Michael's go-ahead, boot 307)

`V9XEGAE` (new: `tools/diag/evergreen_audio_enable*`,
`scripts/build-evergreen-audio-enable.ps1`) writes what
`radeon_audio_hdmi_mode_set`, `dce4_audio_enable` and
`evergreen_hdmi_enable` write, in that order, to the DIG whose front end
runs on CRTC0 (DIG3), each write read back; `off` undoes the enable
bits. INIs `V9XEGAE-*.INI` in the evidence folder.

- **The VBIOS mode is 1280x720p60, not 640x480**: CRTC0's totals read
  1650x750 (CEA VIC 4, 74.25 MHz); the 640x480 desktop is scaled. The
  probe takes clock and VIC from the totals: DTO0 phase 48000 / module
  74250, ACR N 6144 / CTS 74250 at 48 kHz, AVI infoframe VIC 4, 16:9.
- Every write read back as written; the picture stayed (capture
  screenshot after `on`). `HDMI_ACR_STATUS_1` then reads 1800h (N =
  6144 going out); during playback `AFMT_STATUS` reads 50000010h:
  `AUDIO_ENABLE` set, so the encoder takes the codec's stream.
- **The audio DTO is also the HD Audio controller's clock.** With it
  programmed, `V9XRNHD` during the 60 s tone reads `WALCLK` advancing
  ~6.16 million per 256 ms sample (24 MHz, as the specification says),
  the stream position ~49,000 bytes per sample (192 KB/s) and the stream
  running through all 24 samples, its buffer changing every sample.
  Before, with the DTO as the VBIOS left it, the same controller ran at
  ~80 KB/s, `WALCLK` was ~25 times too fast and the stream ended after
  ~2.5 s. So the slow WDMHDA stream was a display-side fault, not
  WDMHDA's.
- **The capture still recorded no tone**: 20 s of the tone playing in
  real time (`17-45-38.mkv`) reads RMS 0.3 throughout, digital silence.
  But so does a control with audio `off` (`17-46-21.mkv`), and the
  earlier recordings' noise (RMS 150-4000) is gone without any change
  here, so it was probably the room microphone ("Mic/Aux", the default
  device). Which OBS source carries the capture card's own audio, if
  any, could not be told through the OBS tools ("Audio Input Capture" is
  a WASAPI id with no name; the video source shows no audio settings).
  The capture result is therefore **unknown, not negative**.
- Left with audio `on` (boot 307) for a listen; a reboot restores the
  VBIOS state.

## The capture is proven; the link carries no audio (18:17-18:23)

Michael plugged his MacBook Pro into the same capture with
"MACROSILICON" chosen as its output: audio arrived in OBS. So the
capture and OBS pass HDMI audio, and the silence is the HD 5450's.
He then reconnected the card and changed the OBS sources ("Audio Input
Capture" no longer exists); recordings since use his setup.

After the replug every register written by `on` still reads as written
(`V9XEGAE-replug.INI`). One recording (`18-22-17.mkv`, audio track as
OBS now mixes it) then covered:

1. the 1 kHz tone through WDMHDA for 15 s;
2. `V9XEGAE test` for 12 s: the audio formatter's own test generator
   (`AFMT_AUDIO_TEST_EN` with `AFMT_RAMP_CONTROL0-3`: max 200000h, min 0,
   step 2000h), which does not depend on the codec at all. Linux never
   uses it, so its waveform is not documented, but it is not silence;
3. `testoff`.

All three phases read RMS 0.1-0.5, digital silence, with no 1 kHz and
no ramp fundamental. **Even the formatter's own signal does not reach
the sink, so the HDMI link is not carrying audio packets.** The likely
reason is the one no register here can change: the VBIOS set the
encoder up in DVI mode (no data islands) at mode set, and DCE4's
encoder mode is not at the DCE5/DCE6 `DIG_BE_CNTL` address (reads 0 on
all six encoders). Linux sets it through AtomBIOS `DIGxEncoderControl`
with `ATOM_ENCODER_MODE_HDMI` at mode set.

## The encoder was in DVI mode; switched to HDMI, the tone arrives (18:23-18:28)

`V9XEGMM /rom` (new switch, as V9XSIMM's) copied the VBIOS shadowed at
C0000h (the HD 5450 is the primary adapter here): 59,392 bytes,
Gigabyte `GV-R545OC-512I/F30`, ATOMBIOSBK-ATI 012.017.000.004 (AMD's
code: kept out of the tree). Its command table 4, `DIGxEncoderControl`
(what Linux runs on DCE4), was run in
`docs/probe/oland-clocks-2026-11-18/atom_sim.py`, seeded from the
`/audio` snapshot, with Linux's v3 parameters for this link (action
`ATOM_ENCODER_CMD_SETUP` 0Fh, 7425 x 10 kHz, DIG 3, 4 lanes, 8 bpc)
and `ucEncoderMode` 2 (DVI), then 3 (HDMI). Traces
`sim-dig-mode2.txt` / `sim-dig-mode3.txt` in the evidence folder. The
two differ only in:

- **`DIG_FE_CNTL` bits 14:12, the encoder mode**: 2 for DVI, 3 for HDMI
  (DIG3 read 01002100h: **DVI**, so the VBIOS drives its HDMI port as
  DVI). DCE4 keeps the mode in the front end; the DCE5/DCE6
  `DIG_BE_CNTL` address reads 0 here, which is why the earlier decode
  found nothing. Then `DIG_START` (bit 10) is set; it reads back clear.
- **`TMDS_CTL_BITS` (720Ch per DIG) bit 0**: 1 for DVI, 0 for HDMI.
- Both write `DIG_CLOCK_PATTERN` 1Fh and leave `TMDS_CNTL` as read.

Names from amdgpu `dce_6_0_d.h`, which matches DCE4 at every register
both name. `V9XEGAE hdmi` (new mode) writes exactly that on a live link:
mode 3, `TMDS_CTL_BITS` 0, clock pattern 1Fh, `DIG_START` pulsed. The
picture stayed; the capture showed it doubled for a moment while it
re-synchronised, then normal.

Recording `18-26-42.mkv` (OBS as Michael set it up), with the enable
from `on` still in place:

| Time | Source | Capture audio |
|---|---|---|
| 7.5-22 s | WDMHDA 26D playing the 1 kHz tone (Sound Recorder) | RMS ~3,000, a single steady 1,000 Hz peak |
| 22.5-35 s | `V9XEGAE test` (formatter test generator) | RMS ~9,900, broadband |
| after `testoff` | nothing | RMS 0.0 |

**HDMI audio works on the HD 5450 under Windows 98**: WDMHDA 26D on
`1002:AA68`, with the display side set up as Linux does it plus the
encoder switched from DVI to HDMI mode. Three things were missing, all
on the display side: the encoder mode (DVI), the audio DTO (which also
clocks the HD Audio controller), and the audio packets, infoframes and
azalia pin state that `radeon_audio_hdmi_mode_set` writes.

## Did 26D's AMD verbs matter here? No

`V9XRNHV rev` (new mode; the verb probe now also accepts AA68) read the
codec's root node through the immediate command interface: vendor
`1002AA01`, revision `00100200h`. Revision byte (bits 15:8) 2: below the
3 at which Linux `patch_hdmi.c` and WDMHDA 26D send the AMD channel-map
verbs, so 26D sent none of them on this card. The working result needed
nothing from the audio side beyond what WDMHDA already did; no WDMHDA
test build is needed for DCE4 (26C was not itself run).

## Where this leaves Phase 0

1. The display side is as hypothesis 1 says: nothing enables HDMI audio
   on DCE4 under the VBIOS mode, and likely not even HDMI data islands.
2. WDMHDA 26D's slow, short stream was the unprogrammed audio DTO: with
   Linux's DTO the controller runs at rate (above). Any display driver
   that enables HDMI audio must program the DTO before the audio driver
   streams.
3. Done for DCE4: the encoder-mode switch plus Linux's enable gives
   audio at the sink. Phase 0's register list is `V9XEGAE`'s `on` +
   `hdmi` (order as run: `on` first, `hdmi` second; the reverse order
   is not tested). Not measured: whether the order matters, what a
   later VBIOS mode set (DOS box, mode change) does to it, and other
   clocks than 74.25 MHz. Phase 3 (the DCE4 backend in `post_mode_set`)
   can start from this list.
