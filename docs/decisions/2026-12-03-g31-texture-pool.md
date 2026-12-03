# G31's GMA 3100: the Gen3 texture pool, 2 MiB of texture memory to 34 MiB

Date: 2026-12-03

Status: implemented on branch `g31-texture-pool`, measured on M-XE3N3X
(ECS G31/ICH7, GMA 3100 `8086:29C2`, 2 GiB, remote help). Pineview's GMA
3150 (`8086:A011`) takes the same change as the same design and has not
run it.

## Why

Asked by Michael after a review of M-XE3N3X. Its BIOS steals 8 MiB
(GGC 0130h, `StolenBytes=00800000`), VBE reports 8,323,072 bytes, and
the desktop is 1280x1024x32, 5 MiB of it. Direct3D had 2 MiB of texture
memory (`T19AvailableTextureMem=0x00200000` in the 1.2.0 release checks
and the viewport-clip run the same day). The row mapped 16 MiB of GMADR
and was not in the texture pool's gate (`[IntelPool]
Result=not-gated-device`).

The pool (docs\plans\intel-gen3-system-memory-textures.md) already runs
on the GMA 950, the GMA 900 and the GM965: 32 MiB of system memory
mapped through the GTT above the stolen run, which the HAL publishes as
a second heap. The G31's capture (`INTELGTT.TXT`) is the 945's shape:
GTT in BAR3 (`BarProvenance=PCI-BAR3-runtime`), 65,536 entries, a
256 MiB aperture at D0000000, the same GGC stolen encoding.

## The change

- The G33/G31 and Pineview rows map 64 MiB of GMADR and name
  `v9x_gma950_engine_pool`, as the GMA 950's row does.
- `intel_pool16.c` and the mini-VDD's pool gate (`loader.asm`) admit
  `29C2` and `A011` on the BAR3 path, beside the GMA 900.

## Measured (M-XE3N3X, boot 13)

The intel-gma package built from this tree (`ab41a24b-dirty`), every
file by WININIT and hash-checked by `run-release-checks -Machine g31`:

- `DpmiMap=04000000:ok`; `[IntelPool] MappedBytes=04000000
  PlanOffset=00800000 PlanBytes=02000000 Result=kept` (mapped at the
  first Enable, kept at the next).
- V9XD32 `T15HeapBase=0x00AF0000 T15HeapBytes=0x02000000`, and
  `T19AvailableTextureMem=0x02200000` (34 MiB), was `0x00200000`.
- Every release probe passes: V9XD32 default, /ddi6 and /ddi5, V9XGLP,
  V9XGLIDP, V9XR3DP, V9XWPRS, V9XFBCMP.

Evidence: the runner's output, outside the tree (scratchpad
`g31-pool`); the keys above are copied from it.

## Not checked

- A game or 3DMark using the pool on this machine (3DMark is not
  installed there).
- Pineview: no machine.
