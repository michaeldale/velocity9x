# Glide 2: 8 of 13 texture formats draw nothing, mipmaps are not used, and three smaller texture faults

Date: 2026-12-31. Measured in a copy of the 86Box guest `Win98SE-Fast-D3D` (`vbe`
package, drawn on the CPU), Windows 98 SE, boot 629, driver and `GLIDE2X.DLL` 1.14.0
build ba5882e89-dirty (`V9XHAL.DLL` CRC32 `A8B2FF77`), 640x480x16, dispbench 0210e34.
Source read at 7bb47a1b6; `src/glide` differs from that build only in where converted
texels are stored.

Status: open. The formats and the one address mode are known in the source; none had a
record. No game is known to be wrong for any of them.

## Measured

dispbench asks 143 Glide 2 cases of textures, fog and the frame buffer: 74 right, 5 refused
as the manual allows, 64 wrong. These are 37 of the 64:

| # | Asked for | Drawn | Cases |
|---|---|---|---|
| 1 | a texture in RGB_332, YIQ_422, INTENSITY_8, ALPHA_INTENSITY_44, ARGB_8332, AYIQ_8422, ALPHA_INTENSITY_88 or AP_88 | nothing: the triangle is left out | 23 |
| 2 | a smaller mipmap level, by size or by bias | the largest level | 10 |
| 3 | one axis clamped, the other wrapped | both wrapped | 2 |
| 4 | new texels downloaded over the texture in use, then a triangle | the old texels | 1 |
| 5 | half of the palette changed by `grTexDownloadTablePartial` | the old palette | 1 |

The witness is 3dfx's own `GLIDE2X.DLL` 2.61.00.0658 on 86Box's Voodoo3, in the same cases.
It has 3, 4 and 5 right, and every format in 1 but the two YIQ ones where they use the first
colour table. It has **no** case of 2 right: this 86Box (2026-08-08) picks the level wrongly,
so 2 rests on the manual alone, as do those YIQ cases, whose fault 86Box has mended since.

Right here: 565, 1555, 4444, P_8 and ALPHA_8, all sizes from 256 to 1 and all seven
aspects, a level taken from the middle of a chain, and palettes changed whole.

## Cause, by reading

1. `v9x_glide_texfmt_supported` (`glide_texfmt.c`) names five formats. For the rest
   `v9x_glide_texture_refill` keeps no copy, and `v9x_glide_texture_bind` skips the draw with
   reason 3. YIQ also needs `grTexNCCTable`, a stub, and the NCC tables, which
   `grTexDownloadTable` only logs.
2. `grTexMipMapMode` logs its mode and stores nothing, `grTexLodBiasValue` is a stub, and the
   bind asks for `V9X_R3D_ABI_MIP_NONE`. Only the largest level is ever converted.
3. `glide_state.c` gives the engine one address mode, CLAMP only if both axes clamp, and
   marks the draw unrecognized. OpenGL has the like (see
   `2026-12-30-gl-1-1-parts-not-drawn.md`).
4. Texture memory is read again at `grTexSource` only. `grTexDownloadMipMap` over the address
   in use changes the bytes, and the draws after it keep the copy. dispbench's case where
   `grTexSource` follows the download is right.
5. `grTexDownloadTablePartial` is a stub.

The choice is made before any engine, so other cards should draw the same; only the CPU
engine was run. `GLIDE3X.DLL` draws through the same code and was not run.

## Ideas, none tried

- 1: six of the eight convert to 4444 or 1555 texel by texel, at a loss of bits; AP_88 needs
  the palette as well, the YIQ two an NCC table. INTENSITY_8 is opaque (Programming Guide,
  table 10.1), unlike ALPHA_8.
- 4: mark the source stale when a download touches its span, and refill at the next draw.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId <config> -Environment 86box -EndpointHost <guest> -Cases cases\GLIDE2.DBC -GrDll C:\V9XGL\GLIDE2X.DLL
./scripts/parse-cases.ps1 -Path '<run>\DBGR.JNL' -Coverage
```

Evidence: dispbench `docs/results/vm-w98se-fast-d3d-v9x/20261231-110953` (this driver) and
`docs/results/vm-w98se-voodoo3-3dfx/20261231-110952` (3dfx's); `DBGR.JNL.SUMMARY.TXT` lists
every case by its mistake. What the cases are is in its `docs/GLIDE-3DCIF.md`, step G2.
