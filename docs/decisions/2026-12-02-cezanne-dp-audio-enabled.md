# Cezanne DP audio turned on from Windows 98: the packets flow at 48 kHz

Date: 2026-12-02. Machine: M-VEYK4N, as in
[2026-12-02 Cezanne: DP audio left off](2026-12-02-cezanne-dp-audio-left-off.md)
(Cezanne 1002:1638 on `vbe`, WDMHDA on 1002:1637, DP to an AORUS FO48U).
Plan: [display-audio-hdmi-dp.md](../plans/display-audio-hdmi-dp.md)
Phase 6. Michael's go-ahead in chat; the owner was at the machine,
playing a MIDI file, and agreed in the agent chat before the write.

## The probe

`V9XRNAE.EXE` + `RNAE.VXD` (new: `tools/diag/renoir_audio_enable*.{asm,c}`,
`scripts/build-renoir-audio-enable.ps1`, from 9429bf9d-dirty). The VxD
runs a list of register reads and read-modify-writes with interrupts
off, refuses any register outside a whitelist (the DCCG audio DTOs, each
encoder's AFMT and DP_SEC audio registers, each endpoint's
HOT_PLUG_CONTROL), and reads each one back. The EXE picks the one encoder
that is enabled, in DP mode and streaming video, and runs Linux's DP
audio enable for it, step by step (`dce110_hwseq.c` order; register
writes from `dce_audio.c` `dce_aud_wall_dto_setup` and `dce_aud_az_enable`,
`dcn10_stream_encoder.c` `enc1_se_audio_setup`, `enc1_se_dp_audio_enable`,
`enc1_se_audio_mute_control`, `link_hwss_dio.c` `enable_dio_audio_packet`).
Not written: an ELD or audio descriptors, since WDMHDA reads neither.

`V9XRNAE state` first (read only): picked encoder 3, values as the
read-only dump. Then `V9XRNAE on` (endpoint 3).

## What happened

Every operation ran and read back as intended
([V9XRNAE-on.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAE-on.INI)):

| Step | Register | Before | After |
| --- | --- | --- | --- |
| DTO1 for DP | DCCG_AUDIO_DTO_SOURCE | 00000030 | 00100010 (DTO_SEL 1, 512 Fs) |
| | DCCG_AUDIO_DTO1_MODULE / _PHASE | 1 / 0 | 6,000,000 / 240,000 |
| source | DIG3_AFMT_AUDIO_SRC_CONTROL | 0 | 3 (endpoint 3) |
| channels | DIG3_AFMT_AUDIO_PACKET_CONTROL2 | 0 | 00000300 |
| az_enable | endpoint 3 HOT_PLUG_CONTROL | 0 | 80000011, then 80000000 |
| clock | DIG3_AFMT_CNTL | 00000100 | 00000101 |
| timestamp | DP3_DP_SEC_TIMESTAMP | 0 | 1 (auto) |
| packets | DP3_DP_SEC_CNTL | 0 | 00000010, 00001110, 00001111 |
| unmute | DIG3_AFMT_AUDIO_PACKET_CONTROL | 04000800 | 00000801 |

`AFMT_60958_CS_UPDATE` and `AFMT_AUDIO_INFO_UPDATE` read back 0 after being
set: they are self-clearing strobes. No visible fault: the agent kept
answering and the owner reported no picture change.

A read-only dump after it
([V9XRNAU-after-on.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-after-on.INI)),
against the one before, changed only in the registers written and in
these, which the hardware sets:

- `DP3_DP_SEC_AUD_M_READBACK` 0 to 0BA4h / 0BA8h (moving between the two
  reads): the encoder now measures Maud from the audio clock. With Naud
  8000h, Maud = 512 x fs x Naud / f_LS gives f_LS = 270.2 / 269.9 MHz for
  fs = 48 kHz: the HBR link rate (2.7 Gb/s), for the 48 kHz stream WDMHDA
  set up. (44.1 kHz would give 248 MHz, no DP rate.) So DTO1, the
  timestamp and the stream's sample rate agree.
- `DP3_DP_SEC_FRAMING4` 20000000 to 0: DP_SEC_AUDIO_MUTE_STATUS cleared.
- `DIG3_AFMT_STATUS` 0 to 40000010: AFMT_AUDIO_ENABLE, and the
  AZ_AUDIO_ENABLE_CHG event; AUDIO_FIFO_OVERFLOW clear.
- Endpoint 3 `DIGITAL_OUTPUT_STATUS` (63h) and `AUDIO_ENABLE_STATUS`
  (6Bh) 0 to 1.

## What it shows, and what it does not

The display side now sends DP audio packets at the stream's rate, which
is everything hypothesis 1 said was missing. The 600 MHz DP reference
clock (Linux's figure) is consistent with the measured Maud, so it is not
a guess any more.

The owner's report, in the agent chat (23:37-23:40 UTC), playing a MIDI
file: "I hear something ... But not that it should be", "only noises",
"humming cracks", "but not music"; the first sound ever from this
monitor under Windows 98. Then: "On stopping i hear one crack", "When
starting i hear humming. But it stopps after seconds", "The music shold
play longer"; the preferred device is "AMD HD Audio" (WDMHDA), and the
hum comes from the monitor. So the sound follows the stream starting and
stopping, and stops seconds into a longer piece: the codec's samples
reach the monitor, but not as music, and not for long. Not yet known:
whether a WAV behaves the same.

Candidates, none tested:

- the stream's content: a hum that fades after seconds is what a DMA
  buffer replayed without being refilled sounds like, which would be the
  audio driver's side (WDMHDA's earlier log on this machine stopped at
  position 44,680, about 0.9 s);
- the sample format seen by the sink: no audio infoframe content
  (AFMT_AUDIO_INFO0 holds its reset value 170h) and no IEC 60958 channel
  numbers (Linux sets those for HDMI only);
- the channel mask 0300h, assumed from Linux's field order, not read.

Not checked: the audio after a mode change, a DOS box, or a reboot (the
state is not kept: nothing re-applies it); the ELD; any channel layout
but stereo.

## The audio driver's side: its DMA and its data are right

`V9XRNHD.EXE` + `RNHD.VXD` (new: `tools/diag/hda_dma_probe*.{asm,c}`,
`scripts/build-hda-dma-probe.ps1`) read the HD Audio controller 1002:1637
(04:00.1, BAR0 F0200000) without writing it: 24 samples 250 ms apart of
WALCLK, INTSTS and every stream descriptor, the running stream's BDL, and
a copy of its cyclic buffer each sample. Two runs while the owner played
music
([positions](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNHD-positions.INI),
[buffer](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNHD-buffer.INI)):

- GCAP: no input streams, four output. Output stream 0 runs throughout:
  control 500006h (stream tag 5, RUN, interrupt on completion), status
  20h (FIFO ready), format 0011h (48 kHz, 16-bit, 2 channels), the tag
  and format the converters on endpoints 0-3 hold.
- LPIB advances at 192,000 bytes per WALCLK second (52,384 bytes in
  0.273 s between the first two samples), the exact byte rate of that
  format, through the 128 KiB buffer, over 5.8 s. The DMA does not stall.
- BDL: 73 entries, contiguous from DEDB0000h, IOC on each, matching CBL
  20000h. (First read here as 73 x 700h = 130,816 bytes, a 256-byte
  shortfall; the probe listed only 64 entries. Drew on GitHub 38: the
  last entry is 800h and absorbs the 256 bytes, so there is no mismatch.)
- The buffer is refilled: about 64 of its 128 1 KiB blocks change every
  250 ms (192 KB/s), sample peaks 10,400-14,700. Three raw copies (not
  committed: they are the owner's music) read as clean 48 kHz stereo PCM:
  smooth waveforms, RMS about 3,000, left/right correlation 0.95-0.96.

So the samples are music up to the controller's DMA. The corruption is
after it: between the controller and the codec's converter, inside the
codec/AZ endpoint, in the encoder's audio path, or in how the monitor
reads the packets. The display-side packet registers after the enable
(V9XRNAU-after-on.INI, decoded): DP_SEC_CNTL 1111h, mute clear, Maud
48 kHz; still at reset: the IEC 60958 channel status words
(AFMT_60958_0/1/2: sampling frequency, word length and channel numbers
0) and the audio infoframe source (AFMT_INFOFRAME_CONTROL0 0), which
Linux does not program for DP either.

## Linux on the same machine, playing music correctly

The reporter read the same registers under Linux through amdgpu's
debugfs `amdgpu_regs` while music played over DP (GitHub 38, second
attempt; the first file was empty because the command assumed `dri/0`):
[linux-amdgpu-regs.txt](../probe/2026-12-02-cezanne-audio-m-veyk4n/linux-amdgpu-regs.txt).
Linux drives the same encoder (DIG3) from the same endpoint (AFMT source
3), with the same channel enable (0300h, so that assumption holds), the
same AFMT_AUDIO_INFO0 (170h) and the same all-zero IEC 60958 words. It
differs in four registers only:

| Register | Linux | Ours | Reading |
| --- | --- | --- | --- |
| DCCG_AUDIO_DTO1_MODULE | 005B6184h | 005B8D80h | 598,874 kHz: 600 MHz less a 0.375 % down-spread (`dce_adjust_dp_ref_freq_for_ss`); ours ignored the spread, 0.19 % off |
| DP3_DP_SEC_FRAMING4 | 00000001h | 0 | DP_SST_SDP_SPLITTING: Linux splits SDPs, which this sink supports |
| DP3_DP_SEC_CNTL | 08501111h | 00001111h | Linux also sends GSP0, GSP2, GSP7 (generic packets, not audio) |
| DP3_DP_SEC_AUD_M_READBACK | 3E4h | 0BA4h | Linux trains the link at 8.1 Gb/s (Maud gives 808 MHz), ReBIOS at 2.7 |

The dump cannot show the endpoint's indexed registers (they need the
index written). Linux's `dce_aud_az_configure`, which our first sequence
skipped, writes one of them: CHANNEL_SPEAKER (25h), with the speaker
allocation and a DP_CONNECTION bit; on our machine it reads 0. That is
the likeliest reason for noise in place of music.

## Next

`V9XRNAE` updated (whitelist: CHANNEL_SPEAKER and DP_SEC_FRAMING4): it
now writes CHANNEL_SPEAKER = 00020001h (FL/FR, DP connection) before
`az_enable`, sets SDP splitting, and uses Linux's DTO1 module 5,988,740.
Retest with the owner listening. If the music comes right, this register
list becomes the Phase 6 hook and the template for Phase 3 on DCE4.

## Retest, 00:26 UTC

`V9XRNAE on` with the three additions
([V9XRNAE-on2.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAE-on2.INI)):
all 22 operations read back (CHANNEL_SPEAKER 00020001h, FRAMING4
00000001h, DTO1 5B6184h). The owner, music playing: "nothing", not even
the hum of the first run. A read-only dump after it
([V9XRNAU-after-on2.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-after-on2.INI))
differs from the first run's only in those three registers and in Maud
(0BACh, the new DTO); `V9XRNHD` shows the DMA still running with music in
the buffer (peaks about 18,000). So one of the three additions silenced
the monitor. `V9XRNAE` gained `nosplit` and `nospeaker` switches to drop
one at a time. `on 3 nosplit` at 00:31 (SDP splitting back to 0, the
rest kept): "nothing". `on 3 nosplit nospeaker` at 00:36 (CHANNEL_SPEAKER
back to 0 as well, so only the DTO module differs from the first run):
"nothing". Then, at 00:41, `off 3` (mute status back to set, as before
the first run) and `on 3 nosplit nospeaker dto600`: the first run's
settings exactly, from the same off state: "nothing". So the first run's
register state, reproduced, no longer gives the hum. The dumps show no
other difference in the registers we read (display side and audio
endpoints). Between the first run and the retests the machine was
restarted twice (Linux and back), so the difference may be outside the
registers we read: the monitor's audio state, or the playback (asked).
Owner, 00:44 UTC: the monitor's volume is on (turned up further), and
its audio works under Linux. Restarting playback: "nothing".

## The codec's channel map (ATI vendor verbs)

Linux's HD Audio codec driver (sound/pci/hda/patch_hdmi.c, the ATI
section) treats a 1002:AA01 codec of revision 3 or later (this one reads
100700h) as fully remappable: `atihdmi_init` sends
`ATI_VERB_SET_MULTICHANNEL_MODE` = single, and
`atihdmi_pin_set_slot_channel` maps each output slot with
`(channel << 4) | ATI_OUT_ENABLE` through verbs 777h-77Ah (even slots)
and 785h-788h (odd slots); for stereo, slot 0 <- channel 0 and slot 1 <-
channel 1. WDMHDA sends none of these AMD-specific verbs. The matching
endpoint registers (MULTICHANNEL_ENABLE 36h, _ENABLE2 57h, _MODE 58h)
read 0 on every endpoint here: every slot disabled. That fits "no
music".

`V9XRNAE` gained a `chmap` switch writing those three registers through
the display side's endpoint index port. Run at 00:49 UTC after `off 3`
(`on 3 chmap`, the rest as Linux): every other write read back, but the
three channel-map registers read back 0 after being written
([V9XRNAE-chmap.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAE-chmap.INI)).
So on this endpoint they change only through the codec's verbs, which is
the audio driver's side. Owner, music playing: "I hear nothing".

Asked of Drew on GitHub 38
([comment](https://github.com/michaeldale/velocity9x/issues/38#issuecomment-7331030318)):
a WDMHDA test build sending, for 1002:AA01 rev >= 3, 772h = 0, 789h = 1,
777h = 01h, 785h = 11h, the other slots 0, and 771h = 0, to the connected
digital pins before the stream starts. With it, the display-side enable
here plus his verbs would be Linux's whole sequence.

### The verbs sent from here (Michael's go-ahead)

`V9XRNHV.EXE` + `RNHV.VXD` (new: `tools/diag/hda_verb_probe*.{asm,c}`,
`scripts/build-hda-verb-probe.ps1`) send codec verbs through the
controller's immediate command interface (HD Audio 1.0a 3.4.3; ICOI 60h,
IRII 64h, ICS 68h), accepting only the AMD verbs 770h-789h and their
gets on nodes 02h-0Dh. WDMHDA keeps CORB/RIRB; the specification does
not promise both paths at once, so each verb waits for the interface and
times out boundedly. 00:54 UTC, `get`: all 24 read verbs answered, with
WDMHDA loaded; on pins 03h, 05h, 07h and 09h, mode 0 (paired), every
slot 0 (off), channel allocation 0
([V9XRNHV-get1.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNHV-get1.INI)).
00:56, `set` (DP audio still on from the `chmap` run): 772h = 0,
789h = 1, 771h = 0, 777h = 01h, 785h = 11h, the other slots 0, on all
four pins; all answered, and read back mode 1, slot 0 = 01h, slot 1 = 11h
([V9XRNHV-set1.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNHV-set1.INI)).
No stream was running at that moment; the owner was asked to start the
music: "nothing". Read back afterwards (`get`, 00:59): the map held
(mode 1, slot 0 = 01h, slot 1 = 11h on pin 09h), and `V9XRNHD` showed
stream 0 running with music in the buffer (peaks about 27,700), DP audio
still on. So the codec channel map, on its own, is not what is missing.

Two more, 01:00 UTC. Get Pin Sense (F09h, added to the verb tool as a
read) on pin 09h answers FFFFFFFFh: presence detect and ELD valid both
set, before and after, so the codec does not gate on those. `V9XRNAE on
3 eld` (new switch, whitelist SINK_INFO0-8) wrote the ELD's sink fields
as `dce_aud_az_configure` does, with the values Linux reported:
SINK_INFO0 4800541Ch, SINK_INFO1 0Bh, SINK_INFO4-6 "AORUS FO48U"; all
read back ([V9XRNAE-eld.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAE-eld.INI)).
AUDIO_DESCRIPTOR0 already reads a stereo LPCM descriptor (07010701h).
Owner, 01:02: "I hear nothing". The owner asked whether to reinstall
WDMHDA; asked not to, since that would reset the codec map.

So with Linux's display-side registers (as far as its dump shows them),
Linux's codec channel map, and the ELD sink fields, all in place and the
stream carrying music, the monitor is silent. Not yet compared with
Linux: the codec's own state while Linux plays (converter, pin and AMD
verb values through `hda-verb`, or `/proc/asound/card*/codec#*` during
playback), and the SMU `UpdatePmeRestore` message.

## The SMU's UpdatePmeRestore (Michael's go-ahead)

`V9XRNSM.EXE` + `RNSM.VXD` (new: `tools/diag/renoir_smu_message*.{asm,c}`,
`scripts/build-renoir-smu-message.ps1`) send one VBIOS SMU message the
way `rn_vbios_smu_send_msg_with_param` does, through C2PMSG_67/83/91 at
58A0Ch/58A4Ch/58A6Ch in BAR5 (mp_12_0_0_offset.h through MP0_BASE
segment 0, as Linux's REG() in that file uses), accepting only
TestMessage, GetSmuVersion and UpdatePmeRestore with parameter 0.
01:07 UTC: GetSmuVersion answered OK with 00403F00h (SMU 64.63.0), so
the mailbox addresses are right; then UpdatePmeRestore: response 1 (OK)
([V9XRNSM-version.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNSM-version.INI),
[V9XRNSM-pme.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNSM-pme.INI)).
Owner's answer pending. The owner also said: "since restarting windows98
i got nothing". The hum came only in the boot before the Linux round
trip; how that boot had started (cold, or warm from another OS) was
asked. Owner, 01:11: "I think it was restarting but i am not sure. The
second time it was also restating." Not settled.

01:13 UTC, a check of the whole state and a known sound: DP3_DP_SEC_CNTL
1111h, endpoint 3 AUDIO_ENABLED, DTO1 set, codec map in place, Get Pin
Sense FFFFFFFFh. A 20 s 440 Hz tone (`C:\V9XDIAG\TONE440.WAV`, 22 kHz
mono 8-bit) played through Sound Recorder by the agent; `V9XRNHD` shows
stream 0 running with full-scale samples in the buffer. Owner:
"nothing". The owner then restarted Windows 98 to repeat the first run's
sequence from a fresh boot.

## Fresh boot, first run's settings again: sound

01:18 UTC, right after the restart, nothing else run: `V9XRNAE on 3
nosplit nospeaker dto600` (the first run's settings: no CHANNEL_SPEAKER,
no SDP splitting, DTO1 for 600 MHz, no codec channel map, no ELD); every
write read back from the same fresh values as the first run
([V9XRNAE-fresh-on.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAE-fresh-on.INI)).
Then the 440 Hz tone through Sound Recorder. Owner: "I hear humming",
"And some peep". Sound Recorder stopped at 1.75 s of 20 (screenshot);
closing it: "Now a short hum". Played again with `V9XRNHD` started in
the same batch file (`C:\V9XDIAG\TONEDMA.BAT`): the DMA ran at the full
192 KB/s for the whole 5.6 s sampled, Sound Recorder reached 19.5 s, and
the owner: "Now humming over 5 Seconds and a crack at the end". A 440 Hz
sine is itself a hum, so this may be the tone. To tell, ten 1 kHz beeps
(0.5 s on, 0.5 s off; `BEEPS10.WAV`, `BEEPDMA.BAT`) were played at
01:22; DMA running during them. Owner: "The same. Humming over 5 Seconds
and a crack at the end". No separate beeps: the sound does not follow
the content (a steady tone and ten beeps sound alike). It follows the
stream: a hum for about 5 s after playback starts, then silence, then a
crack when playback stops. That is the first run's symptom, reproduced.

So the sound depends on the boot, not only on our registers: after the
writes of the later runs (CHANNEL_SPEAKER, SDP splitting, the codec map,
ELD, the SMU message) and a return to the first run's settings, the
monitor stayed silent until Windows was restarted. Which of those left
the sink or the codec in a silent state is not known.

Also found, not tried: Linux sends the SMU message `UpdatePmeRestore`
(rn_clk_mgr_vbios_smu.c, `enable_pme_wa`) before the first audio stream,
to wake the audio block from D3; the patches that added it describe lost
DP audio, not noise.

The enable is still in place on M-VEYK4N (until the next mode change or
reboot); `V9XRNAE off` reverses it.

## Later the same day: WDMHDA 26D on a fresh boot, no listener

Michael asked for the test to run without waiting for the owner, who
had asked that the PC not be restarted (it boots Arch Linux by default).
Boot 22, up 3.5 h, so the display side was the VBIOS's again; WDMHDA 26D
installed (its HDA.SYS is the checked build from the 26D zip, hash
191F4ADE...). Probes in
[../probe/2026-12-02-cezanne-audio-m-veyk4n/](../probe/2026-12-02-cezanne-audio-m-veyk4n/),
files `*-b22-*`.

- `V9XRNAE state` (10:18 UTC): DP_SEC_CNTL 0 on every DIG, no endpoint
  AUDIO_ENABLED: the fresh state.
- `V9XRNAE on 3 nosplit nospeaker dto600`, the first run's recipe: DP3
  DP_SEC_CNTL 00001111h, EP3 HOT_PLUG_CONTROL 80000000h, DTO1 phase
  240000 / module 6,000,000, nothing refused.
- `TONEDMA.BAT` (the 440 Hz tone with V9XRNHD): the stream runs, the
  position advancing through the sampled window.
- `V9XRNHV get` afterwards: **26D has set the codec map that 26C left at
  0**: on pins 03h, 05h, 07h and 09h, multichannel mode (789h) 1, slot 0
  (777h) 01h, slot 1 (785h) 11h, other slots 0, channel allocation 0,
  as Linux's patch_hdmi.c does for a revision 3 codec. Pin sense 09h
  FFFFFFFFh, the others 7FFFFFFFh.

So for the first time both sides are as Linux leaves them on a fresh
boot: the display's DP audio enable and the codec's channel map (still
no ELD written, and no `UpdatePmeRestore`). Whether the monitor plays the
tone is **not known**: nobody was listening. The owner was asked by chat
to play TONE440.WAV and music before any restart and to report.

Owner's answer, 11:05-11:17 UTC, same boot: TONE440.WAV gives "humming
5 Sekonds and a crack in the end"; music: "everything humms but between
2 and 5 Seconds. Nothing else", "and a crack when the music should
ended"; a volume change gives a short hum too. So the codec channel map
does not change the symptom: it is the first run's, a hum that follows
the stream's start and a crack at its stop, never the content. The
owner then restarted ("now I hear nothing", as expected with the
display side back to the VBIOS's state). Still untried together on one
fresh boot: the ELD and `UpdatePmeRestore`; and not compared at all,
the codec's state while Linux plays.

## The owner's VBIOS (2026-12-03)

Posted on
[issue 38](https://github.com/michaeldale/velocity9x/issues/38) as
`cezanne-vbios.rom.tar.gz`: one image, 55,296 bytes, SHA-256
`0f208202bdf5fbcfd41c942219983aaa8dfb99b6192253b72d19380168d45f0e`,
PCI 1002:1638, `113-CEZANNE-021` dated 02/23/22, "Cezanne Generic
VBIOS", AtomBIOS `017.010.000.031`, checksum valid. Not committed (it
is AMD's); the issue attachment is the copy of record.

Read offline (data tables only, no code run): AtomFirmware layout,
FirmwareInfo v3.2 with boot engine and memory clocks of 200 MHz,
IntegratedSystemInfo v1.12, PowerPlayInfo v9.1, Object_Header v1.4.
The display paths are the generic image's: HDMI on UNIPHY A and B, DP on
UNIPHY D and E, so they are not this board's wiring (that comes from
the system BIOS's connector info). Nothing in it changes the audio
question above: the DTO values were already Linux's. It is the image
the native DCN 2.1 work would run its tables from.

## State on 2026-12-04, after 1.3.0 and a ReBIOS update

The owner installed 1.3.0 (`vbe`, 1024x768x16) and updated ReBIOS on
2026-12-03. Read-only, 2026-12-04 ~00:00 UTC, nothing written:
[V9XRNAU-1204.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-1204.INI),
[V9XRNHV-1204-get.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNHV-1204-get.INI).

- Display side: identical to the first fresh-boot dump
  (`V9XRNAU.INI`) except the moving DP_VID_M readback; DP3 still
  carries the picture, DP_SEC_CNTL 0, DTO1 unprogrammed, no endpoint
  AUDIO_ENABLED. DP_VID_M is unchanged, so the new ReBIOS trains the
  same link as before.
- Codec: WDMHDA (driver dated 2026-11-29) has set the AMD channel map
  on pins 03h-09h (mode 1, slot 0 = 01h, slot 1 = 11h), as 26D did on
  boot 22; the endpoint registers 36h/57h/58h now read 1/11h/1. Pin
  sense 7FFFFFFFh on all four pins (presence detect clear, as expected
  with the display side's audio off).

So nothing has moved since boot 22: DP audio is off until `V9XRNAE on`
runs, and the open questions are unchanged (ELD plus `UpdatePmeRestore`
together on one fresh boot; the codec's state while Linux plays).

### ELD and UpdatePmeRestore together, same boot (Michael's go-ahead)

23:43-23:44 UTC, first writes of this boot, in Linux's order:
`V9XRNSM pme` (response 1 before and after,
[V9XRNSM-1204-pme.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNSM-1204-pme.INI)),
then `V9XRNAE on 3 eld`: Linux's whole display-side enable
(CHANNEL_SPEAKER, SDP splitting, the spread DTO1) plus the ELD sink
fields, encoder 3, nothing refused
([V9XRNAE-1204-on-eld.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAE-1204-on-eld.INI)).
WDMHDA's codec channel map was already in place. Then `TONEDMA.BAT`:
stream 0 ran (control 20500006h) with LPIB moving through the buffer
for the whole sample
([V9XRNHD-1204-tone.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNHD-1204-tone.INI)).
Owner, listening, 23:45: "I hear nothing".

So every Linux step we know of, on a fresh boot with the stream
running, gives silence, not even the hum. This matches the 2 Dec runs
that used SDP splitting or CHANNEL_SPEAKER, which were silent too; only
the reduced recipe (`nosplit nospeaker dto600`) has ever made a sound.
Not separated: whether PME and ELD on top of that reduced recipe change
anything (needs another fresh boot). The remaining unknown is still the
codec's state while Linux plays.

## The codec under Linux while music plays (2026-12-04)

The owner's dump from Arch Linux, music playing over DP to the AORUS
(GitHub 38,
[comment](https://github.com/michaeldale/velocity9x/issues/38#issuecomment-7396563480)):
[linux-codec-playing.txt](../probe/2026-12-02-cezanne-audio-m-veyk4n/linux-codec-playing.txt),
`/proc/asound/card0/codec#0`, `eld#0.0-3` and the playback hw_params.

Same codec (1002AA01, revision 100700h), same pin defaults (185600F0
on pins 03h-09h, 585600F0 on 0Bh/0Dh), every pin's widget control 40h
(out) as here. ELD valid only on pin 09h: AORUS FO48U, DisplayPort,
FL/FR, one LPCM SAD (2 ch, 32/44.1/48 kHz, 16/20/24 bit), which is what
`V9XRNAE eld` wrote. Against the endpoint registers under WDMHDA
([V9XRNAU-1204.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-1204.INI)):

| | Linux | Windows 98, WDMHDA |
| --- | --- | --- |
| Converters streaming | 08h only (stream 1, channel 0) | 02h, 04h, 06h and 08h, all stream 5 |
| Converters 02h/04h/06h | stream 0, digital enabled, category 0 | stream 5, digital enabled |
| Converter 08h digital control | enabled, **GenLevel**, **category 02h** (= 0281h) | 0001h: enabled only |
| PCM at the ALSA device | S32_LE, 2 ch, 48 kHz, period 1024, buffer 32768 frames | 16-bit, 2 ch, 48 kHz (format 0011h) |

So the codec differs from Linux's in three ways we had not seen:
converter 08h's IEC 60958 category and level bits (DIGI_CONVERT
byte 1 bit 7 and byte 2), the three other converters carrying the
same stream, and possibly the sample width. The width is not settled:
the converters report 16-bit only (supported sizes 00020070h), yet the
ALSA device runs S32_LE, and the dump does not show the stream format
Linux writes to converter 08h (verb A00h). Linux's AMD vendor verbs do
not appear in /proc either.

None of these was tested. The cheapest next step on the Windows side
is a read of the converters' standard verbs alongside the AMD ones
(F0Dh, A00h, F06h), then, with the owner listening, converter 08h's
category and level set as Linux has them and converters 02h-06h
moved to stream 0.

### Linux's converter settings on Windows 98: still silent (2026-12-04)

`V9XRNHV` gained `conv` (F06h, F0Dh and A00h on converters 02h-08h, pin
09h's sense) and `linux` (converter 08h's digital control to Linux's
0281h through 70Dh = 81h and 70Eh = 02h; converters 02h-06h to stream 0
through 706h), with RNHV.VXD's whitelist widened to those verbs only.

The boot had come from Arch Linux, where the owner made the dump:
DP3_DP_SEC_CNTL read 0 first
([V9XRNAE-1204b-state.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAE-1204b-state.INI)).
00:22 UTC: `V9XRNSM pme`, `V9XRNAE on 3 eld` (Linux's whole display
side). 00:24:06: `TONELNX.BAT` starts the 440 Hz tone, reads the
converters, samples the DMA for 6 s (stream 0 running), then sends
`linux`
([V9XRNHV-1204b-linux.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNHV-1204b-linux.INI),
[V9XRNHD-1204b-tone.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNHD-1204b-tone.INI)).

Before: converters 02h-08h all stream 5 channel 0 (50h), digital 0001h,
format 0011h (48 kHz, 16-bit, 2 channels). After: 02h-06h stream 0,
08h stream 5 with digital 0281h, format unchanged; pin 09h sense
FFFFFFFFh. Every verb answered.

Owner, 00:26: "I hear nothing". So with the display side, the AMD
codec map (WDMHDA), the ELD and now the converters all as Linux leaves
them, the monitor is silent. The sample width is still WDMHDA's 16-bit.

The owner also noted that the only sound so far (the hum) came on boots
restarted from Windows, while this one, like the silent runs on 2 Dec
after the Linux round trip, came from Linux. That fits a state Linux
leaves in the sink or the GPU that a warm restart into Windows 98 keeps.
The next run is on a boot restarted from Windows 98: the reduced recipe
that hummed, then `linux`.

### The same on a boot restarted from Windows 98 (2026-12-04, 00:31 UTC)

The owner restarted Windows 98 from Windows 98 (00:28). DP_SEC_CNTL
read 0 first
([V9XRNAE-1204c-state.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAE-1204c-state.INI)).
`V9XRNAE on 3 nosplit nospeaker dto600`, the recipe that hummed on 2
Dec ([V9XRNAE-1204c-on.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAE-1204c-on.INI)),
then `TONELNX.BAT` at 00:31:52: converters as WDMHDA set them, the DMA
running, then `linux` about 6 s in, every verb read back
([V9XRNHV-1204c-linux.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNHV-1204c-linux.INI),
[V9XRNHD-1204c-tone.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNHD-1204c-tone.INI)).

Owner, 00:32-00:35: "I hear a peep and a crack at the end"; "a short
peep at the start. The peep was a short high tone"; silence between the
peep and the crack. Not the 440 Hz tone, and not the 5 s hum of 2 Dec;
nothing heard when the converters changed. So the Windows-restarted
boot does give sound where the Linux-restarted one gave none (a sound
at start and stop), but the converters as Linux leaves them do not
bring the stream's content through. Whether the peep instead of the hum
comes from this boot or from the `linux` change cannot be told from one
run.

### Linux with 16-bit samples: sample width is not the difference (2026-12-06)

Drew (GitHub 38, 4 Dec 01:52 UTC): Windows 98 does not take 24- or
32-bit formats through portcls (MSDN puts that at Windows 2000 SP3);
WDMHDA keeps its 32-bit capability flag off on 98 because nothing then
played, and portcls cannot pack 16-bit samples into wider containers.
A 24-in-32 test build would mean widening every sample in WDMHDA's DMA
wrapper (`mydma.h`). The owner then switched Linux to 16-bit output and
sent two files made in a ChatGPT session (posted 4 Dec 12:00 UTC):
[linux-16bit-codec-playing.txt](../probe/2026-12-02-cezanne-audio-m-veyk4n/linux-16bit-codec-playing.txt)
(the `/proc/asound/card0/codec#0` dump while playing, without the ELD
and hw_params sections this time) and
[linux-16bit-regs-chatgpt.txt](../probe/2026-12-02-cezanne-audio-m-veyk4n/linux-16bit-regs-chatgpt.txt)
(display registers in an INI layout, plus sections ChatGPT wrote).

Compared with the 32-bit capture of 2 Dec:

- Codec: every node identical. Converter 08h on stream 1, digital
  `Enabled GenLevel`, category 2; the other converters idle. The codec
  advertises 16-bit only (`bits [0x2]: 16`), so the S32_LE of the first
  capture was ALSA's PCM format, not a wider codec format.
- Display: all 106 registers identical to
  [linux-amdgpu-regs.txt](../probe/2026-12-02-cezanne-audio-m-veyk4n/linux-amdgpu-regs.txt)
  except DIG4_AFMT_STATUS (165A4h), given as 04000800h, which is the
  value of the next register, DIG4_AFMT_AUDIO_PACKET_CONTROL. DIG4 is
  unused; most likely a copying slip in the reformatted file.
- The `[AudioFormat]`, `[HDA_Converter]` and `[AMD_Vendor_Verbs]`
  sections (stream format 0011h, ramp rate B4h, channel slots 01h/11h)
  have no raw source in the archive and are not evidence until a raw
  `hda-verb` readback backs them. Stream format 0011h (48 kHz, 16-bit,
  stereo) is what WDMHDA already programs.

Windows 98 after `V9XRNHV linux` (04 Dec,
[V9XRNHV-1204c-linux.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNHV-1204c-linux.INI))
already matches the 16-bit Linux codec state: converter 08h format
0011h, digital 0281h, the others off the stream. Only the stream tag
differs (5 against 1), and the tag only has to match the DMA stream.

So the sample-width hypothesis is dead: with the same 16-bit format,
the same display registers and the same codec state, Linux plays and
Windows 98 does not. What has not been compared is the state these
dumps do not cover: the azalia endpoint registers behind the indirect
index/data pair, the HD Audio controller (1002:1637) stream registers,
and whatever a Linux boot leaves that a warm restart keeps.
