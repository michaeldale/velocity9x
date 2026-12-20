# 915G (GitHub 75): DxDiag flickers a light blue bar and its cube runs fast

Filed 2026-12-20. Status: open; a test build shared with GitHub 56 is
built, not run. [GitHub issue 75](https://github.com/michaeldale/velocity9x/issues/75),
RetroFan90; report V9X-MC3VSZ on the update server (2026-12-19).

## Machine

HP Compaq DC7100 SFF (PC924A, BIOS 786C1 02.15), Pentium 4 630, 4 GiB
DDR400 (also tried at 512 MiB), Windows Me (4.90.3000, QuickInstall
1.1.0). Intel GMA 900 `8086:2582` SUBSYS `3006103C` REV 04, the
desktop 915G/GV, the same chip as GitHub 56. VBE reports 8 MiB
(`VbeVramBytes=8060928`). Desktop 640x480x16. Velocity9x 1.9.0
(`911e582a`).

## Report

In DxDiag's DirectDraw and Direct3D tests: "a flickering and strobing
light blue bar at the upper third of the screen regardless of what
modes are being set", and the spinning cube "way too fast". Turning off
DirectDraw acceleration in DxDiag stops it, and with it Direct3D. Not
the memory size (512 MiB the same) and not write-combining (turned off,
the same).

## Measured (V9X-MC3VSZ, DxDiag's tests)

- 5,413 flips, every one in place when the driver called it done
  (`FlipTakenAtDone=5404`, `FlipNotTakenAtDone=0`); 2 draws into the
  page on screen.
- 5,410 flip intervals over about 91 s of TSC at 3.0 GHz: about 59 flips
  a second, so flips were held to the 60 Hz refresh. The fast cube is
  not flips completing early.
- Plane A on pipe A at 640x480x16 (`DSPACNTR=94000000`, stride 1280).
  Pipe B is also enabled with the same timings, its plane off.
- Watermark written 20 (`WmWritten=011D0114`), as on GitHub 56.
  `PipestatCleared=0`: no underrun record for this run.
- Odd and unexplained: the scanline sampler saw pipe A's DSL only
  between 30 and 271 and never wrap (`ScanAFrames=0`), and the vertical
  blank test said "in blank" in 112 of 188 samples, where 640x480's blank
  is 9% of the frame. Pipe B's counter covered 0-524. Neither turned into
  early flips (above).

## Relation to GitHub 56

The same chip and memory size, both with trouble at 640x480 that the
other modes on GitHub 56 do not have, and both under the watermark this
driver writes. The test build on branch `gh56-915g-bios-watermark`
leaves the BIOS's FW_BLC on the 915G/GV
([GitHub 56 record](2026-12-17-github-56-915gv-640x480-shifted-and-blank.md)).
Whether this machine's bar is the same fault is not shown; a photo of
the screen and DxDiag at 800x600 are the comparisons still to ask for.
