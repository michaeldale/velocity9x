# HD 5450 in the i5-4570: WDMHDA 26D plays, the capture hears nothing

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
