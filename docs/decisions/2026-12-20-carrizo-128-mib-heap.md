# Carrizo 128 MiB DirectDraw heap: PoolZ9 passes, V9XD9 158 PASS

Date: 2026-12-20. Step 7b of
[ati-carrizo-dx9-3dmark03.md](../plans/ati-carrizo-dx9-3dmark03.md).
Machine: HP t630 W9QI1ED7, Radeon R7E `1002:9874`, desktop 1920x1080x16.
Before: [step 4's record](2026-12-20-carrizo-d24s8-stencil.md) found
PoolZ9 out of video memory (`8876017C`), with V9XD32 reporting
`AvailableTextureMem` 12 MiB.

## What changed

The Carrizo row in `carrizo_hw16.c` mapped the ati family's 16 MiB, and
the heap took the VBE's figure clamped to that. The row now maps
**128 MiB** (`V9X_CARRIZO_MAP_BYTES`), the size the Evergreen and GCN 1
rows run with. `ati_hw16.c`'s `v9x_ati_measure_video_memory` now names
the Carrizo, so the heap takes the whole mapping.

Why that size and place:

- **The window.** It ends below the 4 MiB window at BAR0 + 240 MiB
  (`V9X_VI_RING_WINDOW_OFFSET`), which holds SDMA's ring and the CP's
  ring, write-back, fence, shader slots and vertex arena (`vi_cp.c`).
  Nothing else the engines own is in the carve-out.
- **BAR0.** BAR0 is 256 MiB: the t630's MTRR write reads its size as
  `10000000h` (V9XBOOT.INI, `MtrrWrite ... z=10000000` on boot 14).
- **The carve-out.** It is at least 256 MiB: `eng_vi.c` refuses to
  validate unless CONFIG_MEMSIZE is 256 MiB or more, and it validates on
  the t630. Its exact size was not read. VBE's 48 MiB is only what the
  BIOS shows.
- **Why not 240 MiB.** It would fit; 128 MiB is the size proven on the
  other rows with this engine code, and 3DMark03 asks for a 64 MiB-class
  card.

`test_hw16_modes.c`'s heap test now expects the Carrizo to answer with
its mapping. It failed before the change and passes after.

## Run: b3624550, boot 15

Clean build, installed by the release runner (9 of 9 files, `reset` 14
to 15).

- V9XBOOT.INI: `DpmiMap=08000000:ok` (was `01000000:ok`), `VddReserve
  ... vram=134217728` (was 16777216). No tier-0 retry.
- V9XD32 `Result=PASS` at 32 and 16 bpp; **`T19AvailableTextureMem`
  `07C00000` (124 MiB)**, was `00C00000`. T12 `FF`, T13, T19, T24 PASS.
- V9XD9 **`Result=PASS`, 158 PASS rows, no FAIL, no SKIP**. **PoolZ9
  PASS**: the 1920x1080 X8R8G8B8 + D24S8 device is made
  (`CreateDeviceHr=0`), red in front `FFFF0000`, still red behind
  `FFFF0000`, green nearer `FF00FF00`. 158 is the Cezanne's count after
  its own heap fix.
- V9XGLP PASS, V9XGLIDP PASS, V9XR3DP COMPLETE, V9XWPRS PASS, V9XFBCMP
  PASS. The desktop was back at 1920x1080x16 after PoolZ9's full-screen
  device.

## Merge note

The Cezanne's own heap change (4ac88433, 236 MiB) is on
`cezanne-outstanding` after this branch was cut. Both add a row to
`v9x_ati_measure_video_memory`'s list; the merge keeps both lines.

## Not covered

- Mullins keeps the family's 16 MiB; its carve-out is not known.
- The family manifest's `VideoMemoryBytes` for the Carrizo still reads
  16 MiB. No script reads that field, and Cedar's 128 MiB rows leave it
  at 16 MiB too.

## Files

[`../probe/t630-carrizo-step7b-b3624550-2026-12-20/`](../probe/t630-carrizo-step7b-b3624550-2026-12-20/):
the release runner's output, V9XD9.TXT, V9XBOOT.INI and V9XHW.INI.
