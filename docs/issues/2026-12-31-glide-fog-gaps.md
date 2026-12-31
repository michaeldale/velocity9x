# Glide 2: three fog table helpers make no fog, ADD2 and MULT2 are ignored, and table fog goes by the vertex

Date: 2026-12-31. Measured in a copy of the 86Box guest `Win98SE-Fast-D3D` (`vbe`
package, drawn on the CPU), Windows 98 SE, boot 629, driver and `GLIDE2X.DLL` 1.14.0
build ba5882e89-dirty (`V9XHAL.DLL` CRC32 `A8B2FF77`), 640x480x16, dispbench 0210e34.
Source read at 7bb47a1b6; `src/glide` differs from that build only in where converted
texels are stored.

Status: open. The first helper and the fog by vertex are said in the source; none had a
record. No game is known to be wrong for any of them.

## Measured

11 of the 64 wrong cases of dispbench's 143 (textures, fog, frame buffer):

| # | Asked for | Drawn | Cases |
|---|---|---|---|
| 1 | a table from `guFogGenerateExp`, `guFogGenerateExp2` or `guFogGenerateLinear` | no fog | 4 |
| 2 | `GR_FOG_ADD2` or `GR_FOG_MULT2` beside the table or the vertex's alpha | plain fog, both terms | 5 |
| 3 | table fog on a triangle whose W differs much between corners | the fog of the corners, evenly between | 2 |

The witness is 3dfx's own `GLIDE2X.DLL` 2.61.00.0658 on 86Box's Voodoo3, in the same cases.
It has all 11 right. One of the 5 also blends by `GR_BLEND_PREFOG_COLOR`, whose approximation
the source records; the two were not told apart.

Right here: fog by the vertex's alpha, and a table the program made itself, where W is the
same or nearly so across the triangle.

How far 3 goes, W from 64 at the left to 16384 at the right, at four points across, red
of the constant fading into the fog: should be 99 93 8A 77, is 8C 73 5A 42 (hexadecimal).

## Cause, by reading

1. `guFogGenerateExp` (`glide_dll.c`) fills the table with zeros, on purpose since the census
   build. The other two are stubs and **leave the program's array as it was**: whatever was in
   it is then loaded as fog.
2. `glide_state.c` and `glide_core.c` mask the mode with `V9X_GLIDE_FOG_SOURCE_MASK`, and 0x100
   and 0x200 are dropped without a word in the log.
3. `glide_vertex.c` looks the table up at each vertex and says so. The Voodoo does it at
   each pixel.

Made before any engine, so other cards should do the same; only the CPU engine was run.
`GLIDE3X.DLL` was not run.

## Ideas, none tried

- 1: the tables need exp at 64 points, no more; the index to W is there already
  (`v9x_glide_fog_index_to_w`).
- 2: MULT2 is the fog without the colour's term, ADD2 the colour without the fog's. The
  second is ordinary fog with a black fog colour; the first is a black fragment under fog.
- 3: cutting large triangles, or the engines' own table fog where they have it.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId <config> -Environment 86box -EndpointHost <guest> -Cases cases\GLIDE2.DBC -GrDll C:\V9XGL\GLIDE2X.DLL
./scripts/parse-cases.ps1 -Path '<run>\DBGR.JNL' -Coverage
```

Evidence: dispbench `docs/results/vm-w98se-fast-d3d-v9x/20261231-110953` (this driver) and
`docs/results/vm-w98se-voodoo3-3dfx/20261231-110952` (3dfx's); `DBGR.JNL.SUMMARY.TXT` lists
every case by its mistake. What the cases are is in its `docs/GLIDE-3DCIF.md`, step G2.
