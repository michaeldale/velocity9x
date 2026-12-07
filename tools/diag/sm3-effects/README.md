# Shader Model 3.0 effects for EffectEdit

Test shaders for the PS 3.0 step of
[`docs/plans/directx9c-shader-model-3.md`](../../../docs/plans/directx9c-shader-model-3.md).
No game or demo known to run on Windows 98 uses Shader Model 3.0. Each
effect draws a sphere that checks itself: green where the 3.0 feature
agrees with a value worked out another way, a named colour for each
failure.

**EffectEdit does not run on Windows 98** (measured 2026-12-06,
[`2026-12-06-sm3-swvp-measurement.md`](../../../docs/decisions/2026-12-06-sm3-swvp-measurement.md)).
The Summer 2004 SDK's samples are Unicode builds (`RegisterClassW`,
`CreateWindowExW`), and EffectEdit also needs `MFC42U.DLL`. So these
effects are reference shaders in two places:

- On Windows 2000 and later, including the host, in EffectEdit as below.
  This is how the effects themselves were proved.
- On Windows 98 through V9XD9. `scripts/compile-sm3-effects.ps1`
  compiles the listed HLSL shaders to tokens in
  `tools/diag/d3d9_probe_sm3.h`, and V9XD9's SM3 rows draw them
  (`Sm3Outputs`, `Sm3Flow`, `Sm3VposVface`, `Sm3LodDeriv`, `Sm3Constants`, `Sm3Long`). Assembly passes need an assembler fxc does not
  have, so they reach V9XD9 only when a row carries their tokens.

On our driver the rows skip until the caps claim PS 3.0; the runtime
refuses 3.0 shaders before that.

## Running in EffectEdit (not Windows 98)

1. Take `Samples\C++\Direct3D\Bin\EffectEdit.exe` from the DirectX 9.0c
   SDK, Summer 2004 (`dxsdk_sum2004.exe`). Its D3DX is linked in
   statically. That SDK's samples contain no 3.0 shader of their own,
   but its compiler knows the 3.0 profiles.
2. Start it with an effect on the command line, or open one from its
   File menu.
3. With no `XFile` in an effect it draws a unit sphere. Drag to turn it;
   pick another technique from the Technique box.

`scripts/compile-sm3-effects.ps1` compiles every effect as fx_2_0 with
the Windows SDK's `fxc.exe`, and lists each HLSL shader into
`build\sm3-effects`, so you can read the instructions without a guest.
EffectEdit compiles the `.fx` again with its own 2004 compiler, which may
choose differently. Where the instruction matters the pixel shader is
assembly, which assembles to the same tokens under either compiler.

## The effects

| Effect | What it exercises | Pass | Failures |
|---|---|---|---|
| `sm3_flow.fx` (asm PS) | `loop aL, i0` broken per pixel by `break_ge`; dynamic `if_gt`/`else`; `setp_gt` with a predicated write; `call`/`label`/`ret`; `if b0` on the application's boolean (`Invert`) | eight green bands, brighter across x | red loop, blue if/else, magenta predicate, yellow call; `Invert` true gives the complements |
| `sm3_vpos_vface.fx` | `vPos` against the position from the interpolated clip position and `dsx`/`dsy` (within 0.75 pixel); `vFace` against the normal's facing; `texkill`; culling off | green outside faces, teal inside faces (seen through a cut cap), an 8-pixel checkerboard fixed on the screen, grey at the silhouette | red vFace, yellow vPos |
| `sm3_texlod.fx` | `texldl` at LOD k and `texldd` with gradients 2^k/64, on a procedural 64x64 texture whose level k reads red 2^(k-6) | seven green bands up the sphere | red texldl, blue texldd, magenta both |
| `sm3_constants.fx` | c0-c223 all set by the application (no defs, so every register is the application's); c0-c219 read by literal index and summed to 24090, c219 read whole, c223 the tolerance | green | red sum, blue c219 |
| `sm3_vs_outputs.fx`, technique VsOutputs | vs_3_0's ten outputs (TEXCOORD0-7, COLOR0-1) into ps_3_0's ten inputs by semantic, values a colour could not carry | green | red, brightness (n+1)/10 naming the first wrong TEXCOORDn (0.9, 1.0: COLOR0, 1) |
| `sm3_vs_outputs.fx`, technique VsOutputsIndexed (asm PS) | `v0[aL]`, ps_3_0's one relative addressing (inputs only), summing TEXCOORD0-7 | green | red |
| `sm3_flow_hlsl.fx` (HLSL, V9XD9 `Sm3Flow`) | `[loop]`/`[branch]` HLSL as fxc keeps it dynamic: `rep i0` with a break in an `if`, `if`/`else` on y, `if b0` around a nested `rep`; the count (`Count`, i0) and `Flip` (b0) from the application | eight green bands | red loop, blue if/else, yellow b0 or the nested rep |
| `sm3_vpos_vface_hlsl.fx` (HLSL, V9XD9 `Sm3VposVface`) | vPos against the pixel the interpolated position names (no dsx/dsy); vFace's sign; culling off | green front faces, blue back faces | red, with the x and y errors in green and blue (FF8080 is a half-pixel centre offset) |
| `sm3_lod_deriv_hlsl.fx` (HLSL, V9XD9 `Sm3LodDeriv`) | dsx/dsy of vPos and the position against their known steps; a [loop] over an input array (fxc: `v0[aL]`); `tex2Dlod` (texldl) and `tex2Dgrad` (texldd) on a four-level texture the application fills, level k red k/4 | green | red derivatives, blue v0[aL], yellow texldl (its red in blue), magenta texldd (its red in green) |
| `sm3_high_constants.fx` (HLSL, V9XD9 `Sm3Constants`) | every fifth of c0-c220 summed (4950) and c223 read, all 224 set by the application; about 57 instructions, inside the driver's 160 | green | red the sum (how far in green and blue), blue c223 |
| `sm3_constants.fx` again, as V9XD9 `Sm3Long` | the same full check, about 234 slots, which the driver's shader pool now holds; the row sets WorldViewProj at c224, where fxc puts it beside the bound Table | green | as above |

## What came out of writing them

- fxc puts an effect's `bool` in a float register (`c#`, a `cmp`) when
  the branch on it can be flattened, even under `[branch]`, and refuses
  `register(b0)` on a global the vertex shader shares. `sm3_flow_hlsl`
  puts a loop inside the branch, which cannot be flattened, so `Flip`
  lands in b0.
- ps_3_0 has no relative addressing of constants. The assembler refuses
  `c#[aL]` in every syntax; only input registers take `aL`.
- An effect sets an assembly shader's constants only through the pass's
  `PixelShaderConstantF[n]`, one register for each state. Assigned a
  224-entry array, it set c0 alone (black sphere). So the constants test
  is HLSL, with its table bound to `register(c0)`.
- With all 224 registers bound, the Summer 2004 compiler crashed
  EffectEdit (0xC0000005) on an `if` that needed a literal. Today's fxc
  asked for a literal 0 in a `lerp` of constant colours. The test
  therefore has no branch and no literal; its colours come from saturated
  flags.
- Today's fxc compiles a loop over `Table[i]` with an integer-constant
  bound into `rep` and a compare chain, not `loop aL`. It also compiles
  the dynamic if/else into `cmp`. That is why the flow shader is
  assembly.
- An expression of constants alone becomes a CPU preshader in an effect.
  The constants test multiplies every read by an interpolated 1 to keep
  the reads in the pixel shader.

## Checked so far

On 2026-12-06 every effect ran in the Summer 2004 EffectEdit on the host:
Windows 11, NVIDIA GeForce RTX 4060, HAL with hardware vertex processing.
Every effect drew its pass colours. Two broken copies drew their failure
colours: Table[100] set to 101 gave red, and level green 0.4 gave magenta.
That establishes the effects themselves, not anything on Windows 98 or
our driver.

On the 4570 under a measurement HAL that claimed PS 3.0, V9XD9's
`Sm3Outputs` created the vs_3_0/ps_3_0 pair and drew without error. The
core dropped the draw because the runtime's vertex declaration has
FLOAT4 colours, which no FVF describes. See the decision record.
