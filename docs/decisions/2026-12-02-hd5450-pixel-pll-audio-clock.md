# HD 5450: HDMI audio's pixel clock read from PPLL1, not a table

Date: 2026-12-02. Machine: the i5-4570 (W9QI5A83), HD 5450 (Cedar
1002:68F9), HDMI into the MS2109 capture. Boot 316 runs the ati set
from 6e30d3a9-dirty (this change), on branch ati-pat-write-combining, so
it also carries that branch's PAT write-combining fallback (4f3141c7). Probe files in
[../probe/2026-12-02-hd5450-pixel-pll-w9qi5a83/](../probe/2026-12-02-hd5450-pixel-pll-w9qi5a83/).

## Why

The after-mode-set hook (eg_audio16.c) needs CRTC0's pixel clock for the
audio DTO and the ACR values. It knew a clock only by the CRTC totals in
display_audio.c's table, and the VBIOS picks its own output timing per
mode: Quake 3's 1024x768 runs on 1664x798, which the table lacked, so
audio stayed off until a row was added
([2026-12-02-hd5450-hdmi-audio-format-round.md](2026-12-02-hd5450-hdmi-audio-format-round.md)).
Any other unlisted timing would fail the same way, silently.

## Where the PLL is

Linux radeon programs DCE4's pixel PLLs only through AtomBIOS
SetPixelClock and names one register in the block, `EVERGREEN_P1PLL_SS_CNTL`
414h (`P2PLL` 454h). V9XEGAE gained `pll`, a read-only dump of
400h-4FCh (a new read-only window in EGAE.VXD), and `rate /ms:<n>`, a
longer frame count.

| | desktop, 1650x750 | Quake 3 1024x768, 1664x798 |
|---|---|---|
| 400h | 00002001h | 00002001h |
| 404h | 002C0010h | 002D0018h |
| 408h | 00000010h | 0000000Fh |
| 418h | 0 | 00025559h |
| counted clock | 74,250 kHz (600 frames / 10 s; 3,600 / 60 s) | 79,480 kHz (7,183 frames / 120,007 ms); 79,483 kHz (3,592 / 60,009 ms) |

FirmwareInfo (master data table entry 4, revision 2.1) gives the
reference at 52h: 2700, 27 MHz. The desktop decodes exactly:
27 MHz x 44 (404h bits 26:16) / 1 (400h low bits) / 16 (408h) = 74.25
MHz. Only the 400h block changed with the mode; 440h-44Ch (ref 7, fb
296, post 6: 190.3 MHz) stayed the same, and 480h-4ACh look like the
display-clock PLL (Linux's `DCE41_DENTIST_DISPCLK_CNTL` is 49Ch).

Quake 3's mode has a fractional feedback divider (404h bit 3 set, 418h
non-zero). Readings tried against the 79,480 kHz count:

- 45 + fraction, any scaling: at least 81.0 MHz. Killed.
- 44 + 25559h / 2^20 (0.145837): 79,462.5 kHz, 18 kHz low.
- 44 + 152,921 / 10^6 (418h as decimal millionths, the unit
  atombios.h gives SetPixelClock v5's `ulFbDivDecFrac`): 79,475.2 kHz,
  5 kHz low.

The decoding taken is the last one: with the fraction on, the divider
is the integer field minus one plus 418h millionths. The two surviving
readings differ by 0.016 %. The frame count resolves about 0.014 %
(one frame in 7,183), and the timebase was checked only on the
desktop's integer clock (no drift over 60 s), so the choice between them
rests on the atombios.h unit as much as on the count. Either is closer
to the counted clock than the 79,500 kHz table row that already played.

Only one fractional sample exists. Quake 3's r_mode 3, 4, 7, 8 and 11
all came out on the 720p timing (or failed to set: an r_mode written as
7811 by a scripting mistake left Quake 3 refusing to start until it was
launched with `+set r_mode 6`).

## What changed

- display_audio.c: `v9x_display_audio_pll_khz` (reference x (fb +
  frac/10^6) / ref / post, to the nearest kHz) and
  `v9x_display_audio_make_timing` (no VIC, ACR by radeon_audio_calc_cts),
  both by shift-and-add arithmetic because LEAFCODE cannot call the C
  library's 32-bit multiply and divide. A clock that gives the totals a
  refresh outside 23-120 Hz is refused: PPLL2's 190 MHz on 1664x798
  would be 143 Hz.
- eg_audio.c: the PPLL1 field decode above and the FirmwareInfo
  reference read.
- eg_audio16.c: a table miss falls back to PPLL1; DisplayAudio= ends in
  ` pll` when it did, `timing-unknown-no-refclk` or
  `timing-unknown-pll-mismatch` when it could not.
- The 1664x798 row added earlier today is removed, so Quake 3's mode is
  the live test of the PLL path. Host tests: the two PLL readings, the
  computed ACR against the host's calc_cts, every computed table row
  reproduced by the new arithmetic, the refresh refusal, the ROM read.

Gates: build-host and run-checks passed.

## On the card (boot 316)

Quake 3 at 1024x768: `DisplayAudio=on dig3 067Fx031D ddc3 pll`; DIG3 in
HDMI mode (DIG_FE_CNTL 01003100h), DTO0_MODULE 13673h (79,475), 48 kHz
ACR N 6144 / CTS 79,475 (`V9XEGAE-b316-q3-1024.INI`). OBS capture of
demo001 (`Y:/MWD/videos/obs/2026-12-02 23-01-18.mkv`): silence until the
demo starts at 4 s, then game sound every second to the end, RMS 400 to
6,300. Audio sync over minutes was not checked.

## Not known

- Which PLL another VBIOS (Juniper, Redwood) drives CRTC0 from. The
  refresh check stops a wrong PLL being trusted, not a right one being
  missed.
- The CRTC-to-PLL select register; not found in this block.
- Bit 13 of 400h, set on all three PLLs.
