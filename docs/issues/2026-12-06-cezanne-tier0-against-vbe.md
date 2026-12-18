# Cezanne on the ati tier-0 row: four differences from the vbe package the owner reported

Date: 2026-12-06. Machine: M-VEYK4N (Cezanne 1002:1638, ReBIOS, Windows
98 SE, DP into an AORUS FO48U), boots 57-60, the ati package's tier-0
Cezanne row from branch `cezanne-native` installed by WININIT over the
vbe devnode (V9XDISP.DRV, V9XMINI.VXD, V9XHAL.DLL, V9XSETP.DLL,
V9XGL.DLL, ATI3DCIF.DLL; boot 58 adds the DP audio hook's V9XDISP.DRV).
Plan: [ati-renoir-cezanne-gfx9.md](../plans/ati-renoir-cezanne-gfx9.md)
Phase 1, whose gate is "no change in behaviour from vbe".

## Reports (owner, by agent chat)

1. **800x600x16 is "totally glitched"** (02:59 UTC, after a live switch
   by `V9XMSW /set:800x600x16`): horizontal stripes, repeated and shifted
   sideways, the picture stretched; 1024x768x16 fine. Owner: it worked
   under vbe ("yes but not with 256 colors"), later "it was not
   selectable" and "So I am blind there", so whether vbe's 800x600 was
   ever seen working is not settled.
2. **DxDiag's DirectDraw test** (03:34 UTC): "the system seems to get
   slower on 2D rendering and it flickers on the jumping square [the
   white square]"; "on vbe this works fine".
3. **A short error window** (03:39 UTC): "no blue screen", "a short
   window ... that when you get a kernel error, such as rundll". Program
   and text not recorded; it closed before a screenshot.
4. **No sound from DOS programs** (03:43 UTC). DP audio works in Windows
   (the hook, boot 58); DOS sound goes through WDMHDA's or another
   driver's emulation, not the display driver, and the owner reported
   hum from DOS Sound Blaster on 4 Dec, before the hook existed.

## What is measured

- (1) [2026-12-06 scanout dump](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-b58-scanout-800.INI):
  at 800x600 HUBP0 scans an 800x600 RGB565 viewport at 832 pixels =
  1664 bytes, the driver draws at 1664 (V9XBOOT.INI Surface), GDI's
  screenshot is clean, and OTG0's totals are the same in both modes:
  ReBIOS scales every mode to one output timing. The stride is ruled
  out; the owner's "stretched" points at ReBIOS's scaler.
- (2) Boot 62 (bb7d6c9e's ati set, 1024x768x16), `V9XDDP.EXE` from the
  branch build ([V9XDD](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XDD-b62-ati.INI),
  [V9XDD2](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XDD2-b62-ati.INI)):
  Result=COMPLETE in 9.7 s, owner saw only the probe's own patterns. Ten
  WaitForVerticalBlank calls took 166 ms (60 Hz, as GetMonitorFrequency
  says). 640x480 flip chain created; every render-target size (320 to
  1024) passes. The probe has no flip-rate or blit-time keys, so it does
  not settle the DxDiag flicker; it does show one thing the source
  reading below got wrong: V9XHW.INI says `Direct3D=not-advertised
  Direct3DMode=software Direct3DDefault=0`, yet DirectDraw lists a
  "Direct3D HAL" device (HwFlags 451, RGB565 target, 16-bit Z) and the
  probe drew through it. Not investigated.
- (3), (4): nothing measured.

## What differs between the two packages for this chip (source reading)

Both run the same 16-bit and HAL code for a row with no engine: no
FLIP capability, so no display-start flips (`ddhal_core.c`
`v9x_can_set_display_start`), the screen shadow on, VBE mode sets. The
family builds differ in:

- `V9X_D3D_DEFAULT_REQUEST=2` in vbe only: vbe advertises Direct3D on
  the CPU rasterizer by default (V9XHW.INI `Direct3DDefault=2`); the ati
  row advertises none (`Direct3DDefault=0`). DxDiag's Direct3D tests
  therefore differ; its DirectDraw tests should not.
- `V9X_HW16_AFTER_MODE_SET` in ati only: the display-audio hook after
  each mode set (on this row since boot 58; reports 2-3 came after it).
- `V9X_PAT_ROUTE` (vbe, in `_TEXT`) against `V9X_PAT_ROUTE_LEAF` (ati):
  the write-combining fallback. Boot 58's V9XBOOT.INI shows
  `MtrrWrite=refused PatWrite=ok pages=00001000` on the ati row even
  though the row's `write_combine` is 0; what vbe wrote on this machine
  was not read.
- `V9X_VBE16_LEAF` (ati): vbe16.c's code in LEAFCODE; same code.

None of these explains a flickering DirectDraw square by reading alone.

## Next, when the owner is back

- Run `V9XDDP.EXE` (flip and blit probe) on the ati row and read
  V9XDD.INI's flip and vblank counters, then the same on vbe if the swap
  back is cheap (the 1.3.0 vbe files are the hash-matched backup).
- Read V9XBOOT.INI's MTRR/PAT lines under vbe for the write-combining
  difference.
- Ask for the error window's program name next time it appears
  (HyperSnap is installed at C:\HySnapDX).
- 800x600: settle whether vbe's 800x600 ever showed a good picture.
  **Settled 2026-12-07:** the owner could change to 800x600 on vbe
  without the glitch; on the ati row it is glitched again (boot 101,
  V9XMSW `/set:800x600x16`). The fault is ours. DirectDraw at 800x600
  still passes byte-exact (V9XBLTX), so the drawing in memory is right
  and the fault is in what is scanned out.
- Not a simple fix from the desk (2026-12-07). Boot 58 found these
  consistent: ReBIOS's mode 0114h is 800x600 RGB565 at 1664 bytes,
  HUBP0 scans 832 pixels, and the driver's Surface line says 1664
  everywhere. But GDI's screenshot reads the screen shadow, not the
  frame buffer, so "clean" says nothing about what HUBP0 fetches.
  - Next measurement: V9XFBCMP at 800x600x16, comparing the shadow with
    the frame buffer. A row-stride mismatch in the shadow's copy out
    would show as exactly the owner's stripes.
  - Also worth checking: the vbe package's V9XBOOT.INI at 800x600, for
    which mode it set (0113h or 0114h) and its Surface line.
  - The DP audio hook runs after every mode set. Not suspected, since
    OTG0's timing is the same in every mode, but untested at 800x600
    without it.

Status: open.

## The owner on 800x600 at boot 156 (2026-12-12)

During the Phase 1 CP checks (819c6d5c's code, V9XMSW to 800x600x16 and
back), by chat at 07:18-07:19 UTC: "no stripes but it has a glitched
shifted layout. that means that the drawing rows not fit", "still
glitched but not that bad like in the first time", "still not usable.
This layout has problems with the stretched screen". So rows still
disagree between what is drawn and what is scanned at 800x600; the
picture changed since boot 58 (no stripes now), which this record cannot
attribute to one change: the whole ati set moved from 99e5e74d to
819c6d5c. Not measured.

## Report 1 fixed (2026-12-18)

800x600x16 sheared because DCN 2.1 needs a 256-byte multiple pitch and
ReBIOS gives that mode 1664: fixed by rounding the pitch, owner confirmed
on boot 199 ([record](../decisions/2026-12-18-cezanne-scanout-pitch-256.md)).
Reports 2-4 stay open.

The "Direct3D HAL device although `Direct3D=not-advertised`" point under
(2) is explained, boot 202: the machine's SYSTEM.INI has `[Velocity9x]
Direct3D=2`, the software rasterizer requested, and V9XHW.INI says
`Direct3DMode=software`. `Direct3D=` is the chip's manifest word and
`Direct3DMode=` what the boot resolved (ddi.c), so the listed device is
the driver's CPU rasterizer behind the HAL interface, as designed.

Report 2 itself, boot 202 (2026-12-18, branch `cezanne-outstanding`, the
set with SDMA DirectDraw and HUBP0 flips since boot 90): the owner ran
DxDiag's DirectDraw test again: "Everything works :) It seems faster".
Not reproduced on the current build; no measurement beyond the owner's
eye. Reports 3 (the error window) and 4 (DOS sound, WDMHDA's side) stay
open with nothing new.
