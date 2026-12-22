# Cezanne: every textured Glide draw comes out black

Date: 2026-12-21

Status: closed 2026-12-23, fixed. Found by the 1.10.0 release checks. All
five checks pass on the machine at boot 300, `DescribeEngine=13`, and V9XGLP
passes
([record](../decisions/2026-12-23-cezanne-glide-textures-and-flat-shading.md)).

## What was seen

M-VEYK4N (Ryzen 9 5900HX, Cezanne `1002:1638`, GitHub issue 27), the `ati`
package of `824ab1e6`, boot 271, V9XGLIDP
([report](../probe/1.10.0-release-checks-2026-12-21/cezanne/glidp-V9XGLIDP.INI)):

| Check | Read | Expected |
|---|---|---|
| Texture565 | 0000 | F800 |
| TexturePalette | 0000 | 07E0 |
| TexturePaletteChange | 0000 | 001F |
| ChromaKeyed | 0000 | F800 |
| ChromaOff | 0000 | 07E0 |

Every other check passes: the open, clears and flips, untextured triangles,
depth, clipping, lines, snapping, BlendHalf and FogTable. So Glide reaches
the engine and draws; only its textured draws come out black.

On the same boot V9XGLP (OpenGL, textured scenes included) and V9XD32 at 32
and 16 bpp pass. Direct3D's textures on GFX9 needed addrlib's 256-byte
linear rows and GFX9's own T#
([record](../decisions/2026-12-19-cezanne-direct3d-first-light.md)). Whether
Glide's texture download takes another path that misses either is the first
thing to check. Not measured.

## Before this

The Cezanne had no 3D before 1.10.0, so Glide had never run on it. The
t630's Carrizo (GCN 3) passes every V9XGLIDP check in the same release run.

## Cause, found by reading (2026-12-21)

The same boot's V9XR3DP read `DescribeEngine=0`; every other machine in
the run names its engine (the t630's Carrizo 13). `v9x_r3d_describe_body`
(`d3d_core.c`) lists the VI engine's tables by name, and the Cezanne's,
`v9x_d3d_engine_vi_gfx9`, was in neither of its lists: the engine id nor
the surface-texture branch. So the render interface described it as engine
0 with `hw_texture_size_max` 0, Glide kept every texture on the CPU, and
the VI engine refuses CPU levels (`d3d_vi_map.c`) with no fallback behind
it. Every textured Glide draw was dropped over the black clear. The X1200
had the same omission, with the same five failures, in November
(99c78398).

OpenGL passed because the ICD has a software rasterizer behind a refused
CPU-texture draw: on the Cezanne every textured GL draw has been drawn on
the CPU since 1.10.0. Read from `gl_icd.c`, not measured.

## Fix (2026-12-21, not yet run on the machine)

- `d3d_core.c`: the describe names `v9x_d3d_engine_vi_gfx9` as
  `V9X_R3D_ABI_ENGINE_VI` ("Velocity9x Radeon Cezanne") and gives it the
  R7E's surface-texture terms. The textures are placed by
  `v9x_d3d_vi_create_surface` with 256-byte rows, the layout Direct3D's
  pass V9XD32 with.
- `scripts/check-tree.ps1`: every `V9X_D3D_ENGINE_OPS` declared in
  `d3d_internal.h` must be named in the describe. It failed on
  `v9x_d3d_engine_vi_gfx9` before the fix and passes after it.

Owed on M-VEYK4N: V9XGLIDP (the five checks), V9XR3DP (`DescribeEngine=13`),
and V9XGLP. The ICD's textured draws now go to the engine instead of the
CPU, which is a new path on that machine.
