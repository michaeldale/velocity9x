# PS 3.0 caps, slice 5f5: volume textures on the GCN engine

Date: 2026-12-07. Machine: the i5-4570 with the R7 250 (Oland), Windows 98
SE, DirectX 9.0c. Plan: [`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
5f5. Before it: [`2026-12-07-ps30-caps-5f4-stencil.md`](2026-12-07-ps30-caps-5f4-stencil.md).
Evidence: [`docs/probe/volume9-oland-2026-12-07/`](../probe/volume9-oland-2026-12-07/).

## What the 9x runtime does with a volume (measured)

A scratch HAL claimed the volume caps and logged what arrived. V9XD9's
new Volume9 row made a 4 × 4 × 4 managed A8R8G8B8 volume of one level
and one of two levels, filled them with LockBox, and preloaded them.

- **The caps arrive.** The scratch build claimed the caps together with
  D3DFORMAT_OP_VOLUMETEXTURE on the uncompressed formats and
  DDSCAPS2_VOLUME in the video-memory surface caps. The runtime kept
  them: TextureCaps 7EC45h, MaxVolumeExtent 100h
  (`V9XD9-measurement-build.TXT`). The caps without the op were not
  tried. A first run of that build timed out at its exec and fetched
  the previous run's report, which showed no volume caps because that
  HAL claimed none. It nearly went into this record as a finding.
- **Creation.** A volume is one CreateSurface for the whole chain
  (`dwSCnt` 1 or 2):
  - each level a surface of its own width and height (4 × 4, then
    2 × 2);
  - DDSCAPS2 600000h (VOLUME, NOTUSERLOCKABLE), plus MIPMAPSUBLEVEL
    below the top;
  - the level's depth in the MORE structure's ddsCapsEx.dwCaps4 (4,
    then 2), and `dwMipMapCount` the levels;
  - the surface description with DDSD_DEPTH (800000h) and the depth.
- **Upload.** One VOLUMEBLT (op 63) per texture: destination the
  video-memory handle, source the system-memory copy, point (0,0,0),
  box (0,0,0)-(4,4,4). The source's lPitch is 16 and its `dwBlockSizeY`
  (lSlicePitch) 64: DirectDraw sets the slice pitch of a system-memory
  volume.

`V9XD7-volume-create-and-blt.TXT` holds the logged lines.

## What changed

- **Lowering** (`vi_ps20.c`). `dcl_volume` is taken where it was
  refused:
  - texld, texldb and texldp pass three coordinates as they stand
    (texldp divides all three by w);
  - texldl puts the level after the three;
  - texldd on a volume is refused, its gradients being three a
    direction;
  - `info->volume` names the volume samplers.
- **Layout** (`vi_3d.c`, `v9x_vi_3d_volume_layout`). Each level's rows
  are as a 2D level's (whole 64 bytes, widened until a slice is whole
  256-byte blocks). Each level holds its depth's slices, halved down
  the chain, before the next level. This is the cube's order with the
  depth for the six faces: a hypothesis, which the card confirmed for
  both levels.
- **T#.** TYPE 3D (10), with the slices less one in word 4's DEPTH.
- **Placement** (`d3d_vi.c`). A volume list is placed whole in that
  layout. Each level's `dwBlockSizeY` (lSlicePitch) is set to its slice
  bytes, and the volume is remembered by its offset (depth, levels) as
  cubes are.
  - Declined: DXT, sides not powers of two, levels that do not halve,
    a side over 256.
  - A sampler declared a volume must be bound to one, and the other
    way round. 1.x stages refuse a volume, their lookups taking two
    coordinates.
- **VOLUMEBLT** (`d3d_core.c`). It was refused; it is now a CPU copy,
  level by level as TEXBLT copies a texture: the box and point halved
  each level, each slice at its surface's slice pitch (lSlicePitch,
  else rows end to end). The first four are logged with both surfaces'
  pitches.
- **Caps.** A DDI 9 object on an engine with the new
  `V9X_D3D_DX9_VOLUME` bit (the Oland's) gets:
  - VOLUMEMAP, MIPVOLUMEMAP and VOLUMEMAP_POW2;
  - MaxVolumeExtent 256;
  - VolumeTextureFilterCaps as the 2D filters less anisotropy
    (03030300h);
  - VolumeTextureAddressCaps as the 2D address caps less INDEPENDENTUV
    (2Fh), because CLAMP_Z follows U;
  - D3DFORMAT_OP_VOLUMETEXTURE on every uncompressed texture format;
  - DDSCAPS2_VOLUME in the video-memory surface caps.

No new exported function: `v9x_vi_3d_volume_layout` is the builder's,
beside the cube's. Appended fields only.

## Host

- `test_vi_ps20`: 71 programs held to the interpreter, among them a
  volume beside a 2D sampler (plain, projected, biased) and ps_3_0
  texldl on a volume. The model's sampler checks the 3D T# and the
  third coordinate.
  - texldd on a volume is refused.
  - The old "a volume sampler" refusal is now an unknown sampler type.
- `test_vi_3d`: the volume layout (4 × 4 × 4 of two levels, 4 × 4 × 16
  of five, refusals), and the 3D T#.
- `test_d3d_vi_map`: a shader unit's 3D fields; the fixed-function map
  refuses a volume.
- **Mutations.** Lowering a volume with two coordinates was caught. A
  first attempt at that mutation did not compile and so proved nothing;
  it was redone.

## Card

The clean HAL from this tree, at PS 2.0. Volume9, under a `dcl_volume`
ps_2_0 shader, point filtering:

| Case | Read |
|---|---|
| Slices: 4 × 4 × 4, slice k red k × 40h, w across the target | 00, 40, 80, C0 at the four slice centres |
| Level1: the two-level volume biased 1 (level 1 green 40h, two slices) | 004000, 004000, 404000, 404000 |

Both pass, and V9XD9 is `Result=PASS` (every earlier row too). V9XD32 is
`Result=PASS`, T24 included. The VOLUMEBLT log shows the destination
pitch 40h with slice 100h, and the source 10h with 40h.

### The probe's first Level1 case, wrong

With u and v constant the only derivative was w's, a sixteenth of a
texel a pixel, so the LOD was −4. A bias of 1 left it below 0, and the
read was level 0 (`V9XD9-level1-lod-below-zero.TXT`). The row now runs
u a texel a pixel (WRAP), so the LOD is 0 and the bias picks the level.

## Not covered

- **Fixed-function volume textures.** The map refuses them, and nothing
  is drawn; only shaders sample a volume.
- **D3DSAMP_ADDRESSW.** It is not carried; CLAMP_Z follows U, hence no
  INDEPENDENTUV in the volume caps.
- **Linear filtering between slices or levels, and non-square or
  larger volumes on the card.** Only 4 × 4 × 4 was drawn.
- **A DEFAULT-pool volume, UpdateTexture of one, and LockBox of a
  dynamic one.** Not run.
