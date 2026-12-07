# GitHub 38: no audio packets on HDMI/DP, so HD Audio drivers play into silence

Date: 2026-12-01

Status: open, feature gap. Nothing measured on our machines. Plan:
[display-audio-hdmi-dp.md](../plans/display-audio-hdmi-dp.md).

## The request

[michaeldale/velocity9x#38](https://github.com/michaeldale/velocity9x/issues/38),
opened 2026-12-01 by Drew Hoffman, author of the WDMHDA HD Audio driver for
Windows 9x. A GPU's HD Audio function (for example 1002:AA68 beside our
HD 5450) can be fully set up by an audio driver and still be silent: the
display side must send audio packets on the link, and copy the sink's
audio capabilities from its EDID into the codec's ELD. Drew argues this
belongs in the display driver, which already owns the GPU's register BAR;
the audio driver would have to map it behind the Plug and Play manager's
back. It applies to WDMHDA and to ages2001's WINAUDIO. Drew offers
patches on the audio side if needed.

## Related reports (WDMHDA, read 2026-12-01)

- [andrew-hoffman/WDMHDA#98](https://github.com/andrew-hoffman/WDMHDA/issues/98):
  "Will you consider supporting HDMI audio?" No hardware named. Drew:
  Intel HDMI audio has worked on one of his laptops; a 26C test build
  fixes several digital-audio faults, but probably still fails under a
  VESA display driver because enabling the packets is the graphics
  driver's job.
- [andrew-hoffman/WDMHDA#104](https://github.com/andrew-hoffman/WDMHDA/issues/104):
  a Ryzen 9 5900HX mini PC (Cezanne display 1002:1638 rev C4;
  HDMI/DP audio controller 1002:1637, codec "ATI R6xx HDMI" 1002:AA01), booted
  through ReBIOS (no CSM), on our `vbe` package, into a Gigabyte AORUS
  FO48U over DisplayPort to DisplayPort. The reporter is
  EinVersuchIstEsWert, who also opened GitHub 27 (Cezanne support). Sound works on
  Linux and Windows 11; no sound on Windows 98 with WDMHDA 26a or 26C,
  nor with WINAUDIO, nor from DOS (SBEMU). Velocity9x has no Renoir/DCN
  support, so this machine runs `vbe` and nothing enables audio.

## What the attachments show

Downloaded from WDMHDA#104 (six archives). Two kept here:

- [Linux codec dump](2026-12-01-github-38-renoir-linux-codec0.txt): one
  AFG, six converter/pin pairs; pins 03, 05, 07, 09 are `[Jack] Digital
  Out at Int HDMI` (Pin Default 185600F0), 0B and 0D are N/A. 16-bit PCM
  at 32/44.1/48 kHz only. No amplifiers, so no codec volume control. The
  dump carries no ELD (Linux keeps it in `/proc/asound/card*/eld#*`,
  not sent).
- [WDMHDA 26C log on 1002:1637](2026-12-01-github-38-renoir-wdmhda-26c-log.txt):
  under Windows 98 the controller resets, STATESTS shows codec 0, CORB/RIRB
  answers (1002AA01), all four connected pins are enabled with pin control
  40h, the format is set to 48 kHz 16-bit stereo (11h) and the output
  stream runs (position 44,680 at stop, about 0.9 s after start). So the
  HD Audio side moves samples; nothing in the log shows them reaching the
  monitor.

The earlier logs (`wdmhdafaileddebug*.LOG`) are from the Ryzen's own
analogue controller 1022:15E3, which finds no codec even with blind
probing; that is the SoC's audio routing under ReBIOS, not a display
matter, and out of scope here.

Not in any log: the pins' presence-detect and ELD-valid bits
(GET_PIN_SENSE), and the ELD bytes. Those would show directly whether the
GPU side ever told the codec a sink is there.

## What we know about our side, from the source

- Every family sets modes through VBE 4F02h; the BIOS programs the
  encoder. No family writes any audio, AFMT, infoframe or ELD register.
  `grep` for HDMI/AFMT/AZALIA in `src/` finds only comments and the Oland
  golden-register table.
- `V9X_HW16_DEVICE.post_mode_set` (include/velocity9x/hw16.h) runs right
  after each 4F02h: the place a per-chip enable would go.
- The mini-VDD caches EDID block 0 only (loader.asm, 4F15h at init).
  Audio capabilities live in the CEA-861 extension (block 1), which is
  never read. `src/common/edid.c` parses the first detailed timing only.

## Hypotheses (none measured)

1. The VBIOS mode set leaves audio off on every GPU we drive (no audio
   packets, no ELD). Likely, since AMD's and Intel's own drivers enable
   it, but not checked on any of our cards.
2. On HDMI, the VBIOS may drive the link in DVI mode (no data islands).
   If so, audio needs the encoder switched to HDMI mode, which may need
   the link down, not a register flip behind a live picture. On DP,
   audio is secondary-data packets and should be addable on a live link.
3. Without a valid ELD, some codecs mute or report no sink even with
   packets flowing. WDMHDA does not consult them (Drew, below); other
   audio drivers may.

## Questions posted (2026-12-01)

The plan's questions, posted from Michael's account: to the reporter on
[WDMHDA#104](https://github.com/andrew-hoffman/WDMHDA/issues/104#issuecomment-7303025739)
(port and input, Linux ELD and EDID, display PCI id), and to Drew on
[velocity9x#38](https://github.com/michaeldale/velocity9x/issues/38#issuecomment-7303026130)
(pin sense / ELD use, ordering against StartDevice, ReBIOS at POST).

### Drew's answers (2026-12-01)

1. WDMHDA does not read presence detect on digital pins. It assigns the
   same output stream to every digital pin, connected or not. So for
   WDMHDA the ELD and the pin-sense bits are not what makes sound come
   out; the audio packets on the link are. (WINAUDIO and other drivers
   may differ; not asked.)
2. Unsolicited (hot-plug) responses are not handled. An ELD that appears
   after StartDevice would have to be picked up in his headphone-jack
   polling thread, or by re-architecting that part. Moot for WDMHDA
   today, given (1).
3. ReBIOS, or a DOS TSR before Windows loads, could perhaps do it. Some
   Intel chipset BIOSes already enable iGPU audio. He knows of no
   vendor-independent VBE function for it (the VBE 3.0 core spec names a
   "VBE Audio Interface", which he thinks is something else), so a TSR
   would have to know AMD, Intel and NVIDIA across 20 years of chips.

### Reporter's answers on WDMHDA#104 (2026-12-01)

1. Port: DisplayPort to DisplayPort.
2. Linux ELD with sound playing: only pin 09 (converter 08) has
   `monitor_present 1` and `eld_valid 1`; pins 03, 05 and 07 are 0. The
   ELD: version 2, `connection_type DisplayPort`, monitor name
   `AORUS FO48U`, manufacturer 0x541C, product 0x4800, speakers FL/FR,
   one SAD: LPCM, 2 channels, 32/44.1/48 kHz, 16/20/24 bit. No HDCP, no
   ACP/ISRC (`support_ai 0`), audio sync delay 0. The EDID file was not
   sent; the reporter says more can follow at the weekend (Windows 98
   network now through a USB Ethernet dongle).
3. Display PCI id: 1002:1638 rev C4 (Cezanne), at 04:00.0; audio
   function 04:00.1 is 1002:1637.

The ELD is the minimum a DP sink can advertise: basic stereo LPCM. It is
a ready-made expected value for Phase 2's ELD builder test once the EDID
arrives.

## Next

The plan's Phase 0: measure one card we own (HD 5450 in W9QI0DAD, HDMI
into the OBS capture) before writing anything.

2026-12-02: the reporter's machine came online for remote help
(M-VEYK4N) and a read-only DCN 2.1 dump ran there:
[2026-12-02 decision](../decisions/2026-12-02-cezanne-dp-audio-left-off.md).
Hypothesis 1 holds on it: the DP link and video run, but DP secondary
data is off, the DP audio DTO is unprogrammed, no endpoint is
audio-enabled and there is no ELD. Hypothesis 2 does not apply (DP SST).
The next step there is a write probe that turns the DP audio packets on,
with the owner listening; it waits for Michael's go-ahead.

Later the same day the write probe ran (Michael's go-ahead):
[2026-12-02 enabled](../decisions/2026-12-02-cezanne-dp-audio-enabled.md).
DP audio packets now flow at 48 kHz; the owner hears sound from the
monitor for the first time, but noise that follows playback starting and
stopping, not music. WDMHDA's DMA was then sampled read-only: it runs at
the right rate and its buffer holds clean music, so the fault is after
the DMA. Posted to Drew and the reporter, with a read-only Linux register
dump requested from the reporter:
[comment](https://github.com/michaeldale/velocity9x/issues/38#issuecomment-7329983743).

End of 2026-12-02: paused. Linux's display-side values, the codec's AMD
channel map, the ELD and the SMU wake message were all tried without
music; a fresh boot with the minimal enable gives ~5 s of hum and a
crack whatever is played. Drew asked for the AMD verbs in WDMHDA
([comment](https://github.com/michaeldale/velocity9x/issues/38#issuecomment-7331030318)).
Status: open, waiting on Drew or on a Linux codec-state capture.

Same evening: **HDMI audio working on the HD 5450** (DCE4, in the
i5-4570, WDMHDA 26D), once the encoder is switched from the VBIOS's DVI
mode to HDMI and Linux's DCE4 enable is written
([record](../decisions/2026-12-02-hd5450-wdmhda-26d-silent.md)). No
WDMHDA change needed for it (codec revision 2). Posted:
[comment](https://github.com/michaeldale/velocity9x/issues/38#issuecomment-7338388212).
Status: open until the display driver does it itself (plan Phases 1-3).

Drew's answer (1) means
the first test under WDMHDA isolates the packet enable: if the tone
reaches the capture, the packets were the missing piece, whatever the
ELD says. Still owed from the reporter: the FO48U's EDID file.

2026-12-06: the owner's Linux capture with 16-bit samples matches the
32-bit one in every codec node and display register, and Windows 98
after `V9XRNHV linux` already matches its codec state. Sample width is
ruled out ([record](../decisions/2026-12-02-cezanne-dp-audio-enabled.md)).
Still open.

Later on 2026-12-06: **DP audio plays on the Cezanne under Windows 98.**
ReBIOS leaves the DIO's AFMT memories powered down (DIO_MEM_PWR_CTRL
6DB6D800h, where Linux's DCN init writes 0). With that write plus Linux's
enable, the owner hears the test tone and beeps clearly through WDMHDA,
stream unchanged. The stream-tag difference (WDMHDA 5, Linux 1) was tested
first and ruled out
([record](../decisions/2026-12-06-cezanne-dp-audio-afmt-memory-power.md)).
Status: open until the ati driver applies it after each mode set (the
Cezanne row is claimed in the family since this date, tier 0, no hook).
