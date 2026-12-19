# Carrizo DXT: T19's DXT rows pass; 3DMark03's DXT warning is not the 2D path

Date: 2026-12-20. Step 5 of
[ati-carrizo-dx9-3dmark03.md](../plans/ati-carrizo-dx9-3dmark03.md).
Machine: HP t630 W9QI1ED7, Radeon R7E `1002:9874`, desktop 1920x1080x16
(32 bpp for one 3DMark03 start and one V9XD9 run, then put back).
Before: [step 4](2026-12-20-carrizo-d24s8-stencil.md).

## What changed

The Carrizo's limits claim `dxt_textures`, and its ops take
`texture_write_cells` (the DDI 9 TEXBLT into a tiled DXT level). BC1-3
are placed and sampled exactly as on the Oland, through
`V9X_VI_TILE_BC` (13).

The plan asked for a probe that the GFX8 sampler reads the Oland's
layout. Our Carrizo table's GB_TILE_MODE13 is `0x02400008`: ARRAY_1D_
TILED_THIN1, PIPE_CONFIG P2, thin micro-tiling, sample split 2 (Linux
`gfx_v8_0.c`'s Carrizo table). The Oland's 13 is also 1D thin with thin
micro-tiling. 1D tiling has no pipe or bank swizzle, so P2 against the
Oland's P4 should not move a block. The GFX8 T# keeps TILING_INDEX at
word 3 bits 24:20 as SI does. The t630 run below is the probe. Its DXT
textures are 8x8 (2x2 blocks), so it checks the block order inside one
micro tile, not the order of tiles along a row (see "Not covered").

## Run: 4fd42894, boot 12

Clean build, installed by the release runner (9 of 9 files, `reset` 11
to 12).

- V9XD32 `Result=PASS` at 32 and 16 bpp. **T19 Dxt1, Dxt3 and Dxt5
  `pass`**, 0 mismatches each (pitches 10h, 20h, 20h). T24 PASS, T12
  `FF`.
- V9XD9 `Result=PASS`, 137 PASS rows (V9XD9 has no DXT draw row).
- V9XGLP PASS, V9XGLIDP PASS, V9XR3DP COMPLETE, V9XWPRS PASS, V9XFBCMP
  PASS.

## 3DMark03 still warns of DXT

On the 16 bpp desktop 3DMark03 warned of cubes, then of "compressed
textures (DXT1 and DXT3)", then said it could run no game test, as
before this step. On a 32 bpp desktop (`V9XMSW.EXE /set:1920x1080x32`)
it gave the same two warnings. So desktop depth is not the cause
(hypothesis killed).

The DDI level latch was the next suspect: the format list that holds
DXT is answered only to a DDI 8 object. V9XD7.LOG kills that too:
3DMark03's starts read `gdi2-dxversion 902`, `gdi2-caps9` and 13
GetFormat (type 3) calls. 13 is the Carrizo's whole list: five RGB
formats, Q8W8V8U8, V8U8, DXT1/3/5, D16, D24X8, D24S8.

V9XD9 gained a report-only **Formats9** stage: CheckDeviceFormat for
DXT1/3/5 as a texture, a cube texture and a volume texture, on the
desktop format and on X8R8G8B8. On the 32 bpp desktop:

| | Texture | Cube | Volume |
|---|---|---|---|
| DXT1, DXT3, DXT5 on X8R8G8B8 (the desktop) | `0` (D3D_OK) | `8876086A` | `8876086A` |

So the runtime takes DXT textures, and refuses DXT cubes and volumes
with NOTAVAILABLE. The Carrizo claims neither cubes
(`cube_textures_off` 1) nor volumes until step 6. 3DMark03's DXT
warning therefore comes from something other than a 2D DXT texture
check. The likeliest source is a DXT cube or volume check, which step 6
will settle. That is a hypothesis, not a measurement: 3DMark03's own
check was not traced.

## Files

[`../probe/t630-carrizo-step5-4fd42894-2026-12-20/`](../probe/t630-carrizo-step5-4fd42894-2026-12-20/):
the release runner's output (V9XD9.TXT there is the run before Formats9
existed), `V9XD9-formats9-32bpp.TXT` (with Formats9, 32 bpp desktop,
`Result=PASS`), and the 3DMark03 warnings at 16 and 32 bpp.

## Not covered

- DXT textures larger than one 8x8-block micro tile. Tile-row order on
  GFX8 is still unshown. 3DMark03's game tests (step 8) will draw it; 3DMark
  2001 SE is not installed on the t630.
- What 3DMark03 checks for DXT. Re-read after step 6.
- The worktree's release zip did not go missing this time.
