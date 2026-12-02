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
- BDL: 73 entries of 700h bytes, contiguous from DEDB0000h, IOC on each:
  130,816 bytes, while CBL is 20000h (131,072). The specification wants
  the two equal; a 256-byte mismatch, WDMHDA's to look at, would at worst
  click once per 0.68 s wrap, not replace the music.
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

The enable is still in place on M-VEYK4N (until the next mode change or
reboot); `V9XRNAE off` reverses it.
