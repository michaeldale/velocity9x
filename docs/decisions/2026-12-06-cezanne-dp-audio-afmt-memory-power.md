# Cezanne DP audio plays under Windows 98: the AFMT memories were powered down

Date: 2026-12-06. Machine: M-VEYK4N (Cezanne 1002:1638 on `vbe`, ReBIOS,
WDMHDA on 1002:1637, DP to an AORUS FO48U), boots 55 and 56. Follows
[2026-12-02 Cezanne DP audio enabled](2026-12-02-cezanne-dp-audio-enabled.md),
where every Linux register we knew of was matched and the monitor still
gave only hum. Remote help on (the owner's consent); the owner listened.

## Result

With Linux's display-side enable (`V9XRNSM pme`, `V9XRNAE on 3 eld`) plus
one more write, `DIO_MEM_PWR_CTRL = 0`, the 440 Hz test tone plays
cleanly over DP. Owner, 02:14-02:15 UTC: "WORKING", "I hear it CLEAR",
"YES"; the ten 1 kHz beeps that followed: "THATS CLEAR SOUND". The
stream was WDMHDA's own, unchanged (tag 5, 44.1 kHz 16-bit stereo,
format 4011h). One boot, one listener, no capture.

`DIO_MEM_PWR_CTRL` (DCN 2.1, `dcn_2_1_0_offset.h` 1EDEh in DCN_BASE
segment 2, byte offset 14E78h in BAR5) is written to 0 by Linux's
`dcn10_init_hw`, which DCN 2.1 uses, under the comment "power AFMT HDMI
memory". ReBIOS leaves it at 6DB6D800h: seven three-bit fields from bit
11 up, each 011b. The field names are not in Linux's `dcn_2_1_0_sh_mask.h`,
so which memories each field forces is unread; the value written is
Linux's, not a decoded one.

Neither earlier dump read this register (it is outside the DP and AFMT
blocks both dumps covered), which is why matching every register we had
read did not help.

## Evidence

All in [../probe/2026-12-02-cezanne-audio-m-veyk4n/](../probe/2026-12-02-cezanne-audio-m-veyk4n/):

- [V9XRNAU-b56-dio.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-b56-dio.INI):
  read-only dump, boot 56, after `pme` + `on 3 eld`, before the write.
  `V9XRNAU` now also reads the DIO memory-power registers:
  DIO_MEM_PWR_STATUS 000554B8h, DIO_MEM_PWR_CTRL 6DB6D800h, CTRL2/3 and
  DIO_CLK_CNTL 0, DIO_MEM_PWR_STATUS1 01550115h, DIO_CLK_CNTL2 0.
  STATUS1 has two bits per AFMT: AFMT3 (DIG3's, the one carrying the
  picture) reads 0, AFMT0-2 and AFMT4 read 1. The state encoding is not
  in the headers either; AFMT3 reading differently from the idle ones
  matches 0 = on, but a 0 there did not mean its memory worked, since the
  write below changed the result.
- [V9XRNAE-b56-mempwr.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAE-b56-mempwr.INI):
  `V9XRNAE on 3 eld mempwr`, the new switch: DIO_MEM_PWR_CTRL 6DB6D800h
  to 00000000h, read back; the rest of Linux's enable repeated over the
  same state. RNAE.VXD's whitelist gained that one register.
- [V9XRNHD-b56-beeps.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNHD-b56-beeps.INI):
  WDMHDA's stream 0 running (20500006h) during the beeps.

## Hypotheses killed on the way (same session)

**The stream tag.** WDMHDA runs its output stream as tag 5 where Linux
uses 1; on a codec inside the display block the HD Audio specification's
promise that any tag reaches any converter was unmeasured. `V9XRNHV`
gained `retag [t]` (RNHV.VXD pseudo-verb E000000th: clear RUN on the
first output descriptor, poll it clear, write the stream number, restore
RUN, interrupts off) and moved the running stream and converter 08h to
tag 1, boot 55: the DMA kept running at 176 KB/s on tag 1, and the owner
heard the same hum and peeps, no tone. Boot 56, three-part tone (tag 5,
1, 5): "peep on start then hum, but differs", no tone. Then, with tag 5
untouched, the memory-power write gave the clean tone. So the tag is not
it.

Two side facts from that test, both measured on boot 55:

- WDMHDA sets the descriptor's tag once, not at each stream start. Left at
  tag 1 after a stream ended, every later Sound Recorder open hung
  (blank window, descriptor stopped at 00100000h) and putting tag 5 back
  did not recover it; boot 56 came from a Windows 98 restart. `retag`
  therefore restores the tag while the stream still runs (TONETAG.BAT).
- The owner hears short hums with nothing playing once the enable is in
  place, and earlier reported the same from USB audio and DOS Sound
  Blaster. The hum of the 2 Dec runs was the sink's, not our stream's
  content.

## From the driver itself (boot 58)

The list as `V9XRNAE on 3 mempwr` writes it is now the ati family's
after_mode_set for the Cezanne row (`soc15/dcn21_audio.c`, host-tested
against the boot-57 run; `cezanne_audio16.c` maps BAR5 through DPMI and
applies it). Installed by WININIT over boot 57's ati set (V9XDISP.DRV
only, hash-matched), boot 58, a Windows 98 restart, nothing run by hand:

- V9XHW.INI `DisplayAudio=on dig3`.
- [V9XRNAU-b58-driver-hook.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-b58-driver-hook.INI):
  DIO_MEM_PWR_CTRL 0, DTO1 5B6184h/3A980h, DP3_DP_SEC_CNTL 1111h, unmuted,
  SDP splitting on: the measured state.
- Owner: "I hear the windows welcome sound the first time".
- Live switch to 800x600x16 (`V9XMSW /set`), the tone, then back to
  1024x768x16 and the tone again: the registers came back on after each
  mode set ([800x600](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-b58-800x600.INI),
  [1024x768](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-b58-back-1024.INI));
  owner: "sound is good" for both.

Found on the way, not audio: at 800x600x16 the owner saw the screen
"totally glitched"; 1024x768 is fine. ReBIOS gives that mode a 1664-byte
pitch, which V9XMODES.INI reports. The owner says 800x600 worked under
the vbe package, so it is the ati row's regression; not investigated
(plan Phase 1).

## What it means for the driver

The display-audio hook for this family
([display-audio-hdmi-dp.md](../plans/display-audio-hdmi-dp.md) Phase 6,
[ati-renoir-cezanne-gfx9.md](../plans/ati-renoir-cezanne-gfx9.md) Phase 7)
now has a known-good list: DIO_MEM_PWR_CTRL = 0, then Linux's DP enable
as `V9XRNAE on` writes it (DTO1 with the spread, AFMT source and
channels, CHANNEL_SPEAKER, SDP splitting, endpoint enable, AFMT clock,
DP_SEC audio packets, unmute), plus the ELD sink fields and the SMU's
UpdatePmeRestore as this run had them.

Boot 57 (a Windows 98 restart, now on the ati driver's tier-0 Cezanne row
with no audio hook) separated two of them: `V9XRNAE on 3 mempwr` alone,
no SMU message and no ELD
([V9XRNAE-b57-mempwr-only.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAE-b57-mempwr-only.INI)),
then the tone. Owner, 02:46 UTC: "I hear sound", "clear sound", "Its
working". So neither UpdatePmeRestore nor the ELD sink fields is needed.
Still not separated: CHANNEL_SPEAKER and SDP splitting, which that list
keeps, as Linux does. Not checked: after a mode change, a DOS box, or another restart
(nothing re-applies the state yet), music and games (asked), 48 kHz
content, and DCE generations, where the same register name does not
exist.
