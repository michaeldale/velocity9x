# Glide 2: most combine settings are drawn as something simpler

Date: 2026-12-31. Measured in a copy of the 86Box guest `Win98SE-Fast-D3D` (`vbe`
package, drawn on the CPU), Windows 98 SE, boot 628, driver and `GLIDE2X.DLL` 1.14.0
build ba5882e89-dirty (`V9XHAL.DLL` CRC32 `A8B2FF77`, `GLIDE2X.DLL` `0D3EA21A`),
640x480x16, dispbench 4da5191.

Status: open. Known in the source, which says "drawn with the closest mapping"; it had
no record. This measures it.

## Measured

dispbench asks 180 combine settings, 100 of `grColorCombine`, 60 of `grAlphaCombine` and
20 of `grTexCombine`, one square each, and judges them by the Glide Reference Manual's
arithmetic. 21 are right and 159 wrong. Five mistakes are all of the 159:

| Drawn instead | Cases | For example, asked for |
|---|---|---|
| the texture times the vertex colour | 82 | texture plus vertex colour; texture faded by an alpha; the texture inverted |
| alpha: the texture's times the vertex's | 31 | the texture's by one minus the vertex's |
| the texel as it is | 19 | any `grTexCombine` but LOCAL, and its inversions |
| alpha: the vertex's | 17 | 0; the depth; anything of the constant and a factor of the texture's |
| the vertex colour | 10 | **black** (`ZERO`), **white** (`ZERO` inverted), `LOCAL_ALPHA`, vertex plus constant |

The witness: 3dfx's own `GLIDE2X.DLL` 2.61.00.0658 on 86Box's Voodoo3 has 176 of the same
180 right. The other 4 are a short cut of the emulator's rasteriser, and are among the 19
above, so those 4 rest on the manual alone.

## What games would ask for

Behind the 17 presets of `guColorCombineFunction` are 14 different settings. Right are 5:
the constant, the vertex colour, the texture, and the texture times either. **Wrong are
9:**

- `ZERO`, `ONE`
- `TEXTURE_TIMES_ALPHA`, `TEXTURE_TIMES_ITRGB_ADD_ALPHA`
- `TEXTURE_TIMES_ALPHA_ADD_ITRGB` and `DIFF_SPEC_B`, which are the same setting
- `TEXTURE_ADD_ITRGB`, `TEXTURE_SUB_ITRGB`
- `CCRGB_BLEND_ITRGB_ON_TEXALPHA`, `DIFF_SPEC_A`

The cases set these through `grColorCombine`; the `gu` call itself was not made. The
censuses of Need for Speed II SE, Diablo II and Rollcage need none of them. Carmageddon
II and Unreal Tournament each needed a form that was then added. No game is known to be
wrong for this now.

## Cause, by reading

`v9x_glide_combine_result` (`src/glide/glide_state.c`) knows the local value, the other
value and the texture times the local one, and on the alpha unit the other value times
the texture's alpha; `v9x_glide_fades_to_constant` adds one more. All else is
`V9X_GLIDE_RESULT_UNKNOWN`, for which `v9x_glide_map_combine` takes the texture times the
vertex colour if the unit names the texture, and the vertex colour if not. A
`grTexCombine` that is not LOCAL is only flagged.

It is right in all 18 cases it takes for known, and in 3 it does not, which say
something simple in a roundabout way. `V9XGLIDE.LOG` names the first 16 unknown settings
of a run ("unrecognized:") and no more.

The mapping comes before any engine, so other cards should draw the same or refuse. Only
the CPU engine was run. `GLIDE3X.DLL` draws through the same code and was not run.

## Ideas, none tried

1. **What does not read the texture** can be worked out in the DLL at each vertex: 7 of
   the 10 colour cases and 5 of the 17 alpha ones, black and white with them. A product
   of two vertex values is not exact between the vertices.
2. **What the texture unit does with one texture** depends on the texel alone, so it can
   be done when the texture is converted: all 19. It costs a copy for each setting a
   texture is used with.
3. **The texture with an addition, a subtraction or a fade** needs operations the render
   interface does not have (it has replace, modulate, decal and OpenGL's blend), or a
   second pass. That is most of the 82, and an interface change.

## To run it again

On a machine whose own `GLIDE2X.DLL` is Velocity9x's, `-GrDll` is not needed.

```
./scripts/run-bench.ps1 -ConfigId <config> -Environment 86box -EndpointHost <guest> -Cases cases\GLIDE.DBC -GrDll C:\V9XGL\GLIDE2X.DLL
./scripts/parse-cases.ps1 -Path '<run>\DBGR.JNL' -Coverage
```

Evidence: dispbench `docs/results/vm-w98se-fast-d3d-v9x/20261231-100604` (this driver) and
`docs/results/vm-w98se-voodoo3-3dfx/20261231-100553` (3dfx's): `DBGR.JNL.SUMMARY.TXT` lists
every case under its mistake. What the cases are is in its `docs/GLIDE-3DCIF.md`, step G1.
