# HD 5450: HDMI audio from the ati driver itself; EDID block 1 is the gap

Date: 2026-12-02

Machine: the i5-4570 (W9QI5A83) with Michael's HD 5450 (Cedar 1002:68F9,
Gigabyte GV-R545OC-512I) on HDMI into the USB capture, WDMHDA 26D on the
audio function, boots 309-312. Follows
[the probe result](2026-12-02-hd5450-wdmhda-26d-silent.md); plan
[display-audio-hdmi-dp.md](../plans/display-audio-hdmi-dp.md) Phases 1-3.

## What was built (main after this record)

- **Phase 1, EDID block 1.** The mini-VDD reads block 1 through VBE
  4F15h (BL=01h, DX=1) when block 0 counts an extension, and serves it as
  EDID_CHUNK indices 8-15 (`V9X_VBE_EDID_EXT_CHUNKS`, `V9X_VBE_EDID_EXT_COUNT`
  in V9XMAPI.INC / vbe_cache.h, check-tree's contract list).
- **Phase 2, shared module.** `src/common/display_audio.c`: CEA-861 sink
  parse (HDMI VSDB, LPCM SADs, speaker allocation), the timing table
  (totals to pixel clock, VIC, aspect and Linux's ACR N/CTS, precomputed
  because LEAFCODE cannot divide), the DCE4 DTO and the AVI infoframe.
  Host tests (`tests/host/test_display_audio.c`) hold it to the values
  measured on this card and the ACR rows to radeon_audio_calc_cts.
- **Phase 3, DCE4 backend.** `src/chipsets/ati/evergreen/eg_audio.c` builds
  the register list (Linux's radeon_audio_hdmi_mode_set order, then the
  DVI-to-HDMI encoder switch); the host test applies it to a model of the
  VBIOS state and checks every register against what the card read back
  when audio first worked. `eg_audio16.c` (LEAFCODE) runs after every mode
  set through a new `V9X_HW16_OPS.after_mode_set` hook (both enable16.c
  paths; only in a family defining `V9X_HW16_AFTER_MODE_SET`, the ati one),
  for the DCE4 rows (Cedar, Juniper, Redwood), reading CRTC0's totals and
  the six DIG front ends, and applies each operation through
  `V9xEgAudioRmw` (runtime.asm, a 32-bit read-modify-write on a 128 KiB
  selector). Its outcome is `DisplayAudio=` in V9XHW.INI.
- `_TEXT` budget: the ati image is at 57,341 of 57,344 bytes; vbe16.c and
  the new runtime.asm helpers moved to LEAFCODE to make room
  (`V9X_VBE16_LEAF`). Other families' images are unchanged.

## Install on this machine

The 5450 was on Windows' Standard VGA driver. Pointing its devnode at the
Intel class key and swapping files did not load our driver (Windows kept
vga.drv: the class key's MatchingDeviceId is the HD 4600's). Installed
properly by Device Manager, Update Driver, Have Disk from `C:\V9XATI`
("Velocity9x AMD Radeon HD 5450 (Cedar)", class key `Display\0002` now the
ati install), then `reset`. The Intel set's eight SYSTEM files the ati
package shares names with were copied off first (session scratchpad,
`intel-gma-system-backup`); the HD 4600 is hidden by the BIOS while the
card is fitted (config space reads FFFFFFFFh).

## Results

| Boot | Build | DisplayAudio= | Capture |
| --- | --- | --- | --- |
| 309 | first build | `no-cea-extension` | not recorded |
| 310 | + block-1 diagnosis | `edid-block1-not-cea b0=00` | not recorded |
| 311 | measurement build: missing block 1 treated as an HDMI stereo sink (not committed) | `on dig3 0671x02ED` | **1 kHz tone, RMS ~5,365, steady for the 15 s played, silence before and after** (`19-16-30.mkv`) |
| 312 | final build | `edid-block1-not-cea b0=00` | audio left off, as designed |

- **The driver's own path works**: with no probe, the hook found DIG3 on
  CRTC0 at 1650x750 (1280x720p60, 74.25 MHz), applied the list after the
  mode set, the picture stayed, and WDMHDA's tone reached the capture
  cleanly.
- **This VBIOS ignores DX in 4F15h**: the "block 1" it returns begins 00h,
  block 0's header (block 0 reads `v=0103 preferred=1280x720 ext=1`,
  V9XMODES.INI). So the sink gate never sees the capture's CEA block, and
  the final build correctly leaves audio off. Not known yet whether other
  BIOSes (Juniper, Redwood boards) do the same.

## Open

1. EDID block 1 needs another route on this card: the GPU's own DDC (Linux
   reads EDID over hardware I2C, radeon_i2c / AtomBIOS
   ProcessI2cChannelTransaction) or GPIO bit-banging, or a decision to fall
   back to a heuristic when block 1 is unreadable. Michael to decide.
2. Not yet run: a mode change and a DOS-box round trip with audio on (the
   hook runs on both paths; untested on the card).
