# Ironlake mobile (issue 28): no Direct3D since 1.1.0; the mini-VDD refused the ring's reserve above 64 MiB

Date: 2026-12-04. Status: **fixed (950b01ec, first committed as
65e5a8f2 on branch `ilk-ring-reserve` before a rebase), released in
1.3.0; measured on the reporter's Ironlake with the 1.2.0-based test
build `2f8ee5a8`.**

## Seen

[GitHub issue 28](https://github.com/michaeldale/velocity9x/issues/28),
Wraith1080, Acer Aspire 4740 (Ironlake mobile `8086:0046`): 3DMark 99,
2000 and 2001 find no Direct3D since 1.1.0; on 1.0.0 3DMark 99 ran at
1366x768x32 at about 30 fps. With the desktop at 32 bpp and 3DMark 2001
started, `V9XHW.INI` reads `Direct3DMode=none` and `EngineStamp=type=
00000003 caps=00100004 ring=00000000`: the engine was found and its ring
never opened. (A first file, from a boot where no DirectDraw program ran
and an 8-bit desktop, had pointed elsewhere.)

## Cause

1.1.0's 7b43193c made both Ironlake rows map 128 MiB of GMADR. Its
message said the ring's reserve "was already placed from the VBE figure,
1 MiB below it (aperture 7EF0000)". It was not: `v9x_vbe_vram_bytes` is
clamped to the mapping (`v9x_vram_usable_bytes`), so under the old
16 MiB mapping the reserve sat at 15 MiB. With 128 MiB mapped the clamp
let the BIOS's 134,152,192 bytes through, and the reserve moved to
127 MiB (`7EF0000h`). The mini-VDD's `V9xMini_I9xx_Ring_Open` refuses a
reserve past `04000000h - V9X_I9XX_RESERVE_BYTES_TOTAL` (64 MiB, Gen3's
largest stolen setting), so the ring never opened and the descriptor
withheld Direct3D, on every boot.

## Fix

The bound is 128 MiB (`08000000h`). The reserve is placed from the
BIOS's own figure, and the reporter's INTELGTT.TXT (0.56.2) showed GTT
entries 0-7FFEh linear from BSM, so the reserve is stolen memory.

## Measured

- The reporter's Ironlake, test build `2f8ee5a8` (issue 28, 2026-12-03):
  `EngineStamp=type=00000003 caps=00102414 ring=8BE99000`,
  `Direct3DMode=hardware`, 3DMark 99 at 1366x768x32 in hardware, 2,785
  (Race 30.0 fps). They report 3DMark 2001 offers no hardware renderer
  on this chip; not looked into.
- The netbook's GMA 950, whose ring takes the same check, runs the main
  build with the fix (boot 389) and the 1.2.0-based test build
  `2f8ee5a8` (boot 390), every release probe passing on both.
- Posted on issue 28 as `velocity9x-1.2.0-2f8ee5a8-intel-gma-ilk-test.zip`
  (SHA-256 80394913...).

## Done when

The reporter's EngineStamp shows a non-zero ring and 3DMark 99 runs.
