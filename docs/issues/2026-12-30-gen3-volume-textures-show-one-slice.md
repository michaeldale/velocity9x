# GMA 950: a volume texture shows one slice whatever is asked, for two reasons

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 547, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), 640x480 at
16 bits, dispbench 9006a01.

Status: **fixed, measured on the GMA 950** (`1abed1700`), but for one limit: a
dynamic volume with levels is sampled at its largest on the 945 family. The first
cause was measured, the second read at `04ff996f4`. Volumes on Gen3 are new since `018a09ee2`; no release has them.

## Measured

Volumes of 32x32x8 and 16x16x8, each slice of its own colours, through DirectX 9
fixed function: 14 of 18 cases wrong.

- **Filled by LockBox, every slice lands on the first.** The runtime answers a
  slice pitch of 0, at every level: a program that steps by it writes all slices to
  one place, and the last stays. Whichever of the eight is asked
  for, the eighth shows.
- **Filled through the managed pool, the first slice shows,** whichever is asked
  for: 16 of 18 wrong. There the slice pitch is right and the upload too, by
  VOLUMEBLT and `volume_slice`, so it is the draw that never looks past slice 0.

V9XD9's Volume9 passes: its volumes are in the managed pool and drawn under a
pixel shader, so it meets neither fault.

## Cause

1. `v9x_d3d_i9xx_create_volume` (`src/display32/d3d/d3d_i9xx.c`) does not set
   `dwBlockSizeY`, the surface's slice pitch. The other engines that place volumes
   do (`d3d_vi.c`, `d3d_ga102.c`, `d3d_eg.c`, `d3d_svga.c`).
2. The stages' own program cannot sample a volume (`is_volume` is refused: "This
   translator's lookups are a 2D map's or a cube's"), and the draw then goes to the
   fixed-function bind, which takes the surface as a flat map: slice 0. Which way
   each of these draws went was not traced.

Volumes were claimed for pixel shaders 2.0, but the caps cannot say so, and
`ValidateDevice` says these draws are fine.

## Ways to fix it

One slice pitch serves only a layout whose slices are evenly apart. Gen3's puts the
smaller levels' slices side by side, so those need a Lock copy, or LockBox refused.
For the draw, `v9x_i9xx_ps20_build` already samples volumes for shaders.

## The fix

- **The draw.** The core gave the stages' own program only a stage on a cube, so a
  volume never reached it: the draws went to the fixed-function bind. It now gets a
  volume stage too, on an engine that says it samples them there
  (`V9X_D3D_DX9_VOLUME_STAGES`, Gen3 alone), and `v9x_i9xx_ps11_build` declares the
  sampler VOLUME and reads three coordinates.
- **LockBox.** `v9x_d3d_i9xx_create_volume` answers each level's slice pitch. A
  volume made `D3DUSAGE_DYNAMIC` with several levels cannot have one for the lower
  levels in the 945's layout, so there those levels are laid out evenly for the
  program and the sampler is held to level 0: right slices, without mipmaps. The
  915's layout is even at every level and keeps them.
- The runtime says `DDSCAPS2_HINTDYNAMIC` when it creates such a volume: V9XD9's
  has its level 1 answer 20h, which only the even layout gives.

Host tests: a volume under the stages' program against the model's sampler, the
licence, and the layout a slice pitch reaches; they failed first. V9XD9 has two new
rows, `Volume9Stage` and `Volume9Dynamic`, which say WRONG and do not fail the run,
since no other engine was held to them. How the other engines draw a volume on a
fixed-function stage was not looked at.

### Measured

The GMA 950 netbook, boot 548, `1abed1700`:

- V9XD9 `Volume9Stage` and `Volume9Dynamic` PASS. Its failing rows are those known
  there before; the other release probes read as on 1.13.1.
- dispbench's 18 volume cases, dynamic volumes: the 14 that failed on boot 547 are
  12 right and 2 not, and of the 4 right then 2 are. The 4 wrong now all ask for a
  smaller level of a six-level volume and get the largest, the limit above.
- Over its 749 cases: 350 correct where 337 were, 126 broken where 136 were, the
  same 10 end the program. Three of the gains are part locks of DXT textures, not
  this change's.

Not run on a GMA 900, 3100 or 3150. The 915's layout keeps all levels; that is from
the host test alone. [Reports](../probe/gen3-volumes-gma950-2026-12-30/).

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D8 -Db3dDepths 16 -Cases cases\C5.DBC
```

Fixed means the 18 `volume` cases pass.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, run `20261230-145557`, the `.JNL`
files. The slice pitches and the managed run are from a copy of
dispbench made for it, and not kept there.
