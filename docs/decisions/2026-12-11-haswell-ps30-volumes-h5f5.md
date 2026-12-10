# Volume textures on Haswell (H5f5): Gen7's 2^L slices to a row, and VOLUMEBLT told where each slice goes

Date: 2026-12-11. The 4570 (HD 4600), boots 465-466. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H5f5. Evidence:
[`docs/probe/haswell-ps30-h5f-2026-12-11/`](../probe/haswell-ps30-h5f-2026-12-11/)
(`*-run5-volumes.TXT`). Before:
[`2026-12-11-haswell-ps30-caps-h5f.md`](2026-12-11-haswell-ps30-caps-h5f.md).
The Oland's:
[`2026-12-07-ps30-caps-5f5-volumes.md`](2026-12-07-ps30-caps-5f5-volumes.md).

## The layout

The PS lowering already took `dcl_volume`, sending three coordinates.
What Haswell lacked was a place for a volume and a surface state to name
it.

Gen4-8 lay a 3D surface's level L out with its slices 2^L to a row. Slice
q sits at x (q mod 2^L)·wL and y (q >> L)·hL from the level's first row,
each level below the last row of the one before, wL and hL aligned as a
2D level's. This is Mesa's `brw_miptree_layout_texture_3d`, recalled,
not read in the PRM here.

Above level 0, no single slice pitch describes that once a level has more
slices than fit one row: any volume deeper than 4. The core's VOLUMEBLT
copied each slice at the surface's slice pitch, so the engine now says
where a slice is.

## What changed

- **`v9x_intel_hsw_voltree`** lays the levels out and
  **`v9x_intel_hsw_voltree_slice`** gives a slice's bytes from the tree's
  start (`hsw_3d.c`).
- **`v9x_intel_hsw_surface_3d`** builds the surface state. It is
  SURFTYPE_3D (2), with the slices less one in DW3 31:21 and the MIP
  count.
- **Placement** (`d3d_hsw.c`, `v9x_d3d_hsw_create_volume`).
  - The runtime's list (level 0 first, the depth in each level's
    dwCaps4) is placed as one block on 4 KB.
  - Each level surface's address is its slice 0.
  - The volume is remembered by level 0's offset with its edges, levels
    and texel size, and forgotten when the block is released.
  - Declined, for DirectDraw: DXT, an edge past 256 (MaxVolumeExtent), or
    levels that do not halve.
- **Sampling.**
  - A volume bound to a 2.0-3.0 sampler is a 3D surface with its own
    levels.
  - A `dcl_volume` sampler must have one bound, and a volume must not be
    bound to any other sampler.
  - Fixed function, PS 1.1 and 1.x stages refuse a volume.
- **VOLUMEBLT** (`d3d_core.c`). A new engine op, `volume_slice`, appended
  to `V9X_D3D_ENGINE_OPS` as its comment requires, gives the linear
  address of a slice of a level. The copy writes there. Engines without
  it keep the slice pitch.
- **Caps.** Haswell's limits gain `V9X_D3D_DX9_VOLUME`, so the core
  publishes the volume caps, D3DFORMAT_OP_VOLUMETEXTURE and
  DDSCAPS2_VOLUME, as for the Oland.

No new exported function beyond the builders.

## Host

`test_intel_hsw_3d`:

- 4 × 4 × 4 of three levels: rows 0-15, 16, 18; pitch 64.
- 4 × 4 × 16: level 1's eight slices two to a row from row 64, and level
  2's four in one row from row 72.
- Slice offsets in both.
- Refusals.
- The 3D surface state's type, depth and MIP count.

## Card

Boot 466, the HAL of this tree. The first three tries to install it
(boot 464) failed on the wifi: `put` of the 1.7 MB HAL timed out three
times, and a V9XD32 report download timed out too, while small requests
went through. A `reset` with nothing pending (boot 465) cleared it.

| Case | Read |
|---|---|
| Volume9 Slices: 4 × 4 × 4, slice k red k × 40h | 000000, 400000, 800000, B80000 (C0 at five bits): PASS |
| Volume9 Level1: two levels, LOD biased to level 1 | 004000, 004000, 404000, 404000: PASS |

Level 1 has two slices side by side in one row. Its second slice reads
red 40h, so it was copied to and sampled from x = wL, not one slice pitch
on. That is the hook's path and the layout's both. V9XD9 and V9XD32 are
`Result=PASS`. Blend9, Bias9, Sampler9, Size9 and Point9 still pass.

## Not covered

- **A level with more than one row of slices** (a volume deeper than 4)
  is laid out by the host-tested rule. No card run has drawn one.
- **D3DSAMP_ADDRESSW** is not carried. Z takes the combined address, as
  on the Oland.
- **LockBox of a video-memory volume, and DEFAULT-pool volumes**: not run.
  A lock of level L > 0 would see the slices at lSlicePitch, which this
  placement does not set.
