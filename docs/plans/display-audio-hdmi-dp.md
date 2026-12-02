# Display audio: audio packets and ELD on HDMI and DisplayPort

Date: 2026-12-01

Status, 2026-12-02 night: Phases 1-3 built for DCE4 and in the ati
driver (EDID block 1 through the mini-VDD, `display_audio.c`, `eg_audio.c`
+ `eg_audio16.c` on a new `after_mode_set` hook); the driver's own path
put the tone on the capture. The HD 5450's VBIOS ignores DX in 4F15h, so
block 1 is read over the card's own DDC lines (`atom_ddc.c`, GPIO
bit-banging from GPIO_I2C_Info), and HDMI audio now works from the driver
alone, also after a mode change
([record](../decisions/2026-12-02-hd5450-hdmi-audio-from-the-driver.md)).
Open on DCE4: a DOS-box round trip; Juniper and Redwood untested.

Earlier: Phase 0 done on DCE4, 2026-12-02 evening: HDMI audio works on
the HD 5450 in the i5-4570 under Windows 98 with WDMHDA 26D, once a
probe switches the encoder from the VBIOS's DVI mode to HDMI and writes
Linux's DCE4 enable
([record](../decisions/2026-12-02-hd5450-wdmhda-26d-silent.md); probes
`V9XEGAE on` + `hdmi`). The display/audio driver split and why no
WDMHDA test build is needed for DCE4 are in "Display driver vs audio
driver". Phase 6 probes ran on the reporter's Cezanne (no
working audio yet: see its section); Phases 1-5 not started. Record:
[2026-12-01 GitHub 38](../issues/2026-12-01-github-38-display-audio-packets.md).
Not in 1.0 or 1.1 scope until Michael says so.

## Goal

When a WDM HD Audio driver (WDMHDA, WINAUDIO) plays through a GPU's
HDMI/DP audio function, sound reaches the monitor. The display driver's
part: after each mode set, if the sink's EDID advertises audio, turn on
audio packets on the active link and give the codec an ELD built from
the EDID. The audio driver keeps the codec, streams and volume.

Success is measured, not heard by ear: a tone played in Windows 98 shows
up in a capture of the HDMI output (OBS on W9QI0DAD's HDMI, recorded to
`Y:/MWD/videos/obs`, checked with `ffmpeg -af astats` or a spectrum).

## Constraints

- Layering as `src/common/mtrr.c`: EDID and ELD decoding, N/CTS and DTO
  arithmetic are pure C with host tests; register writes live in the
  family backend, called from `post_mode_set`.
- No INI key or V9X3D verb gating it (no gated defaults on the dev
  driver). The gate is the sink: EDID with a CEA-861 extension that
  sets "basic audio" or carries Short Audio Descriptors. HDMI also
  needs the HDMI vendor block; a DVI sink gets nothing, since data
  islands on a DVI monitor can break the picture.
- One fix per display-engine design across every chip that has it
  (same design, same fix), but each generation measured before it ships.
- Mode sets stay VBE 4F02h. If the VBIOS leaves HDMI in DVI signalling
  and only a full encoder re-program fixes it, that is a decision for
  Michael, not something to slip in. Measured on DCE4 (2026-12-02): the
  VBIOS does leave HDMI in DVI mode, but switching it is three register
  writes on the live link (the mode field, `TMDS_CTL_BITS`,
  `DIG_START`), not a re-program; the picture stays.

## Design: one shared module, one backend per display engine

There is no vendor-neutral way to do this. VBE sets modes and nothing
else; no VBE call enables display audio (Drew, GitHub 38: the VBE 3.0
"VBE Audio Interface" is something else). Every GPU needs the same
steps (audio packets on, audio clock, encoder audio source, endpoint
audio-enabled, ELD), but the registers move with each display-engine
generation, so the work is per generation, not per card:

| Generation | Chips we drive or have reached | Register reference |
| --- | --- | --- |
| AMD DCE4/5 | HD 5450, HD 5570, HD 5770, Cayman | Linux `radeon/evergreen_hdmi.c` |
| AMD DCE6 | Oland, Trinity | Linux `radeon/dce6_afmt.c` |
| AMD DCE8 | Mullins | Linux `amdgpu/dce_v8_0.c` |
| AMD DCE11 | Carrizo | Linux `amdgpu/dce_v11_0.c` |
| AMD DCN 2.1 | Renoir/Cezanne (vbe only) | Linux `display/dc/dcn21`, `dce_audio.c`; probed 2026-12-02 |
| Intel Gen5-7.5 | Ironlake, SNB, IVB, HSW | Linux `i915/display/intel_audio.c` |
| NVIDIA | GT218, G96 | out of scope (display engine through the EVO channel) |

So the code splits in two:

1. **Shared, host-tested** (`src/common/display_audio.c`, Phase 2): the
   sink gate (CEA-861 basic audio or SADs, HDMI VSDB for HDMI), the ELD
   from the EDID, HDMI ACR N/CTS, DP and DTO arithmetic. Pure C with
   unit tests, the `mtrr.c` pattern. Every backend calls it; none
   re-derives it.
2. **One backend per generation**, register writes only: find the
   encoder actually driving the screen (as `V9XRNAE` finds the enabled,
   streaming DIG on DCN 2.1), then that generation's enable sequence.
   Called from the family's `post_mode_set`, which `enable16.c` runs after
   each 4F02h on both mode-set paths (lines 1313 and 1438 at writing).
   Every other path that changes the mode (DOS box return, resume) has
   to reach it too: Phase 3 lists them.

Which package carries a backend:

- **Native families** (`ati`, `intel-gma`): the backend sits beside the
  family's other hardware code, in its LEAFCODE segment if `_TEXT` is
  full.
- **`vbe`**: today it never touches chip registers, which is why it runs
  on any card. Giving it audio means a short PCI-id table in `vbe_hw16`
  that picks an audio backend and nothing else (no acceleration): the
  "tier-0 row" of Phase 6. That changes what `vbe` is, so it is Michael's
  decision, taken once a backend is proven on a native family. Without
  it, a `vbe`-only chip gets no display audio. Renoir/Cezanne is `vbe`
  today, but Michael plans native support for it (2D, 3D; 2026-12-02),
  so its DCN 2.1 backend goes in that family and does not need the
  tier-0 row.

## Display driver vs audio driver (measured on the HD 5450, 2026-12-02)

Linux splits it the same way: radeon/amdgpu write every display
register, the HD Audio driver only talks to the controller and codec.
Everything below on the display side depends on the mode, the pixel
clock or the EDID, which only the display driver knows, sits in the
display BAR, and is undone by every VBIOS mode set; so it is redone
after each one.

| Step | Depends on | Owner |
| --- | --- | --- |
| Encoder in HDMI mode, not DVI (DCE4: `DIG_FE_CNTL` 14:12 = 3, `TMDS_CTL_BITS` 0, `DIG_START`) | sink is HDMI (EDID HDMI VSDB) | display |
| Audio DTO (also the HD Audio controller's clock, see below) | pixel clock | display |
| ACR N/CTS | pixel clock | display |
| AVI infoframe | mode (VIC, aspect) | display |
| Null/GC packets, audio infoframe send, 60958 channel status, audio packet setup, `AUDIO_SAMPLE_SEND` | sink takes audio | display |
| Azalia pin: HDMI/DP connection, speaker allocation, SADs, lip-sync, `AUDIO_ENABLED` (the codec's presence/ELD view) | EDID audio blocks | display |
| AV mute around the writes (`HDMI_GC`) | mode set | display |
| Controller, CORB/RIRB, streams, converter format, pin control | the audio driver's own | audio |
| AMD channel-map vendor verbs (codec revision 3+, e.g. Cezanne) | codec revision | audio (WDMHDA 26D has them) |
| Reading the sink's capabilities (ELD) if it wants them | codec verbs | audio, reading what the display side wrote |

No run-time messages are needed between the two drivers on DCE4: the
audio format the codec stream uses is picked up by the formatter itself
(`AFMT_STATUS` format trigger), and everything else is set once per mode.

Consequences measured on the HD 5450:

- **The DTO clocks the HD Audio controller.** With the VBIOS's DTO
  (phase 0, module 1) WDMHDA's stream ran at ~80 KB/s and stopped after
  ~2.5 s; with Linux's DTO it ran at 192 KB/s with a 24 MHz wall clock.
  So the display side must program the DTO before anything streams. In
  Windows the first mode set comes before any sound; DOS sound (SBEMU)
  before Windows would not get it.
- **No audio-driver test build is needed for DCE4.** The codec reads
  `1002AA01` revision `00100200h` (revision byte 2), below the 3 at which
  Linux and WDMHDA 26D send the AMD vendor verbs, so 26D ran on it exactly
  as earlier WDMHDA builds would (26C itself was not run). The working
  path was entirely display-side. Rev-3+ codecs (DCE6 and later, the
  Cezanne's is `100700h`) are where 26D's verbs matter; the Cezanne case
  is still open.
- **Mode sets.** The backend runs from `post_mode_set` on both 4F02h
  paths, the DOS-box return and resume, with AV mute set first and
  cleared last, as Linux does. Untested: whether WDMHDA's stream survives
  a mode set mid-playback, and whether a plain mode change (no DOS box)
  puts the encoder back in DVI.
- **The gate is the EDID.** HDMI mode and audio only when block 1 has
  the HDMI VSDB and basic audio or SADs; a DVI sink is left in DVI mode
  with nothing sent. That makes Phase 1 (EDID extension blocks) a
  prerequisite of the backend.

The display driver does not send codec verbs in the shipping design;
`V9XRNHV` doing so was a probe.

## Order when this resumes

1. **Phase 0: done on DCE4** (HD 5450 in the i5-4570, 2026-12-02): the
   register list is `V9XEGAE`'s `on` followed by `hdmi`. The HD 4600 is
   the next in-house check for Intel when its HDMI/DP output can feed
   the capture.
2. **Phases 1-2:** EDID extension blocks (block 1 cached by the mini-VDD;
   the capture's EDID is the first fixture), then the shared module
   with host tests whose expected values are the HD 5450's measured
   ones (74.25 MHz: DTO 48000/74250, ACR N 6144 / CTS 74250, the AVI
   bytes `00281033h`/`4`/`0`/`02000000h`).
3. **Phase 3:** the DCE4 backend in the `ati` family from that list, all
   mode-set paths, then measured on the HD 5450: picture, tone, and a
   mode change and DOS box round trip while audio is on. No WDMHDA
   change needed for it.
4. **Phases 4-5:** the other AMD generations, then Intel, each with a
   read-only dump first and an owner or capture check.
5. **Phase 6 (DCN 2.1):** only after the above, and after the
   Cezanne's noise is understood (codec state under Linux; a WDMHDA build
   with the AMD verbs). It lands with native Cezanne support when that
   work starts; the `vbe` tier-0 decision is then only for chips with no
   native family.

Tools already in the tree for this work, all from 2026-12-02 on DCN 2.1:
`V9XRNAU` (read-only display-audio dump), `V9XRNAE` (enable sequence with
per-step switches), `V9XRNHD` (read-only HD Audio DMA sampler, copies
the cyclic buffer), `V9XRNHV` (AMD codec verbs through the immediate
command interface), `V9XRNSM` (VBIOS SMU message). The two HD Audio ones
(`RNHD`, `RNHV`) also accept the HD 5450's AA68 since 2026-12-02 (`RNHV
rev` reads the codec's vendor and revision). For DCE4: `V9XEGMM /audio`
(read-only dump), `V9XEGMM /rom` (the shadowed VBIOS, for
`docs/probe/oland-clocks-2026-11-18/atom_sim.py`), and `V9XEGAE`
(`state`, `on`, `off`, `hdmi`, `dvi`, `test`, `testoff`). The
simulator's DVI-vs-HDMI comparison of `DIGxEncoderControl` is how the
encoder-mode registers were found; the same step will find them on the
other AMD generations.

## Machines

| Target | Machine | Audio function | Output to measure |
| --- | --- | --- | --- |
| Evergreen DCE4 (HD 5450 Cedar) | the i5-4570 (W9QI5A83) since 2026-12-02 | 1002:AA68, codec 1002AA01 rev 00100200h | HDMI into OBS capture: working |
| SI DCE6.4 (Oland 6611) | M-BXMFA8 (remote help) | to read | owner's monitor |
| DCE6.1 (HD 7660D Trinity) | M-D7TFW4 | to read | owner's monitor |
| DCE8.3 (Mullins), DCE11 (Carrizo) | M-JJN1ZZ, M-XP7053 | to read | unknown |
| Intel HSW / IVB / SNB | 4570, M-P2BQPT, M-NZHWBR | to read | 4570 is VGA only |
| DCN 2.1 Cezanne 1002:1638 | M-VEYK4N (WDMHDA#104 reporter, remote help) | 1002:1637 | reporter's FO48U, DP to DP, pin 09 = endpoint 3, owner listens |

W9QI0DAD comes first: we own it, it is HDMI into a capture that records
audio (to confirm in Phase 0), and DCE4's audio is the best documented
(Linux `radeon/evergreen_hdmi.c`, `evergreen_audio`).

## Phases

### Phase 0: measure before writing (W9QI0DAD, read-only)

1. Confirm OBS records the capture device's audio track. Play a known
   tone from Windows 98 under ATI's own Catalyst driver if one installs
   on this card; if Catalyst gets sound through, that is the control.
2. Install WDMHDA (latest Drew release) on AA68 with the `ati` package.
   Record its debug log, GET_PIN_SENSE and ELD if the debug build prints
   them. Expect silence (hypothesis 1).
3. Read-only register dump after a 4F02h mode set, under our driver:
   DIG front/back-end mode (HDMI or DVI), `HDMI_CONTROL`, `AFMT_*`,
   `HDMI_ACR_*`, infoframe control, `AZ_*` endpoint/pin registers,
   DCCG audio DTO. A V9X probe in the existing style (the Oland/Trinity
   read probes are the pattern). Then the same dump under Catalyst
   playing sound, if (1) worked: the difference is the write list.
4. Write `docs/decisions/2026-12-xx-cedar-hdmi-audio-registers.md` with
   both dumps and which hypotheses they killed. Hypothesis 2 (DVI mode)
   decides whether the rest of the plan is a register enable or an
   encoder re-program.

### Phase 1: EDID extension blocks

The mini-VDD collects only block 0. Read the extension count (block 0
byte 126) and the CEA-861 block through 4F15h with block number 1, at
the same init point; keep it cached as block 0 is. Check the 98 DDK's
4F15h limits and that VBIOSes on our cards answer block 1 (some return
block 0 again: compare). DDC failure stays non-fatal.

### Phase 2: pure logic, host-tested (`src/common/display_audio.c`)

Failing tests first, from real EDIDs (W9QI0DAD's monitor, the OBS
capture's EDID, the FO48U's if the reporter sends it, checked against
the ELD Linux built from it, recorded in the issue record):

- CEA-861 parse: basic-audio bit, Short Audio Descriptors, speaker
  allocation, HDMI VSDB present.
- ELD v2 build (HD Audio spec 7.3.3.34): for chips whose codec takes
  raw ELD bytes, and the per-format descriptor words AMD's `AZ_*`
  registers take instead.
- HDMI Audio Clock Regeneration N/CTS for 32/44.1/48 kHz from the pixel
  clock (HDMI 1.4 table, then the general formula), and the DP Maud/Naud
  and DCCG DTO arithmetic for the DCE generations.
- The sink gate above as one function, so the backends cannot disagree.

### Phase 3: Evergreen DCE4 backend (W9QI0DAD)

In `cedar_hw16.c`'s `post_mode_set` (or a LEAFCODE helper if `_TEXT` is
full): find the DIG driving the active CRTC, program ACR, the AVI and
audio infoframes, AFMT audio source, the AZ endpoint (ELD/descriptors,
connected and ELD-valid), and enable. Write the register list only from
Phase 0's dump and Linux's `evergreen_hdmi.c`, citing both. Then the
tone test through OBS at 640x480 and 1024x768, 16 and 32 bpp, and across
a mode change and a DOS box return. Gates: `check-tree`, `build-host`,
`run-checks`.

### Phase 4: the other AMD display engines we drive

Cayman/Trinity (DCE5/6.1), Oland (DCE6.4), Mullins (DCE8.3), Carrizo
(DCE11). Register offsets differ per generation (Linux `dce6_afmt`,
`dce_v8_0`, `dce_v11_0`); the logic module does not. Each one: a dump
(Phase 0 step 3) and a sound check by the owner or by capture.

### Phase 5: Intel Gen6/7/7.5

HSW/IVB/SNB ELD and audio enable (`AUD_PIN_ELD_CP_VLD`, `AUD_CONFIG`,
`*_AUD_EDID_DATA`, DIP enable for HDMI; transcoder HDMI vs DVI mode),
from i915's `intel_audio.c`. Needs an HDMI or DP output into something
that plays or records sound; the 4570 is on VGA today. Drew reported
Intel HDMI audio once working on his laptop, so check first whether
the VBIOS already leaves it on there.

### Phase 6: Renoir/Cezanne (GitHub 38's machine, WDMHDA#104)

We do not drive DCN at all; that machine runs `vbe`. Options, for
Michael to choose after Phases 0-3 show what DCE needs:

- a tier-0 `ati` row for the Renoir/Cezanne display ids whose only
  native hook is `post_mode_set` audio enable on DP (DCN 2.1 DIG
  stream encoder SDPs, AZ endpoint, DCCG audio DTO, from Linux
  `dcn10_stream_encoder.c` / `dce_audio.c`), the way `ati_hw16.c` rows
  name hardware so they can grow hooks; or
- leave it and say so on the issue.

2026-12-02 (later): Michael plans native Renoir/Cezanne support (2D and
3D), so the first option becomes the family's own `post_mode_set` hook
rather than a tier-0 row, and the second is off the table. The machine
is powered off for now.

No hardware here: every step would be a probe build the reporter runs,
with a read-only dump first. Their link is DisplayPort, where audio
should not need a re-train (hypothesis 2 is HDMI-only).

2026-12-02: the reporter's machine is on remote help (M-VEYK4N), and the
read-only dump has run there (`V9XRNAU`,
[decision](../decisions/2026-12-02-cezanne-dp-audio-left-off.md)): DIG3
drives DP SST with video running; DP secondary data, DTO1, AUDIO_ENABLED
and the ELD are all off. So Phase 6 now runs ahead of Phase 0 on real
hardware. Next: a write probe (DTO1, `DP_SEC_AUD_N`, AFMT source to
endpoint 3, AUDIO_ENABLED, then `DP_SEC_CNTL`), owner listening; it waits
for Michael's go-ahead. If it gives sound, that register list is the
Phase 6 hook, and Phase 0 on the HD 5450 tests the same idea on DCE4.

2026-12-02, later: the write probe ran (`V9XRNAE on`,
[decision](../decisions/2026-12-02-cezanne-dp-audio-enabled.md)). Every
write read back; the encoder now measures Maud for 48 kHz on the HBR
link, mute status cleared, the endpoint reports audio enabled. The owner
hears sound from the monitor for the first time, but noise, not music: a
hum when playback starts that dies after seconds, a crack when it stops.

Where it stands at the end of 2026-12-02 (details in the decision
record): WDMHDA's DMA runs and carries clean music; Linux's display-side
values (its register dump), the codec channel map (AMD vendor verbs, sent
from here), the ELD sink fields and the SMU UpdatePmeRestore were all
tried. Only a fresh boot with the first, minimal enable gives sound, and
that sound ignores the content (a tone and ten beeps both give ~5 s of
hum and a crack). Not yet known: what the codec does with the stream
under Linux. Next, when the reporter or Drew can: the codec's state
under Linux while it plays (`/proc/asound/card*/codec#*`, the AMD verbs
read with `hda-verb`), and a WDMHDA build that sends the AMD verbs
itself. The DCE4 HD 5450 (Phase 0) is still unmeasured and may be the
quicker route to a first working enable.

NVIDIA GT218 (HDA via the NV50 display's SOR, needs the EVO channel we
do not use) and anything older without an HDA function are out of
scope.

## Questions: posted 2026-12-01, answered

Full answers are in the issue record. What they change here:

- WDMHDA does not read presence detect or the ELD; it feeds every
  digital pin the same stream. So for WDMHDA the audio packets alone
  decide whether sound comes out. Phase 0's WDMHDA test therefore
  measures the packet enable by itself, and Phase 3 can land the packet
  enable before the ELD write if that splits the work usefully. The ELD
  stays in scope for other audio drivers (WINAUDIO not asked).
- WDMHDA has no hot-plug (unsolicited response) handling, so the boot
  order question does not matter for it today.
- No vendor-independent VBE call enables display audio. A ReBIOS or DOS
  TSR route would need per-vendor code like ours; that is Drew's and
  the ReBIOS author's to take up, not part of this plan.
- Reporter: DP to DP into the FO48U, display 1002:1638 rev C4. Linux
  shows pin 09 connected with a valid ELD (stereo LPCM, 32/44.1/48 kHz,
  16/20/24 bit, FL/FR). That ELD is the expected output for Phase 2's
  builder test once the reporter's EDID file arrives (not yet sent).

## Open risks

- VBIOS leaves HDMI in DVI mode (hypothesis 2): may force an encoder
  re-program, a much larger change.
- Audio clocks (DCCG DTO) on chips where we have not brought up clock
  control; Phase 0 shows whether the BIOS already set them.
- A DOS box return or a mode change from another path that skips
  `post_mode_set` would drop audio: list every mode-set path in Phase 3.
