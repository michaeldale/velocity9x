# Pixel shader 2.0 on Gen3 (GMA 900, 950, 3100, 3150)

Status: 2026-12-07, proposed; nothing built. Step 8 of
[`directx9c-shader-model-3.md`](directx9c-shader-model-3.md), chosen by
Michael after the Oland claimed PS 3.0. Follows
[`gen3-ps11-pixel-shaders.md`](gen3-ps11-pixel-shaders.md), whose encoder
(`i9xx_fs.c`), host model (`tests\host\i9xx_fs_sim.c`) and draw_shader
this reuses.

## Goal

DirectX 9 pixel shaders 2.0 on the Gen3 engine, so that a GMA 950 runs
V9XD9's PS 2.0 and 1.x rows, drawn by the same shared core the Oland
uses. Shader Model 2 only: no PS 3.0 (the fragment program has no flow
control), no vertex shaders (software vertex processing, as on the
Oland). DirectX 8 programs stay at DDI 8, unchanged. Speed is not the
goal.

## The fit

ps_2_0 against the i915 fragment program. The ps_2_0 limits are from
`um\d3dhal.h` and Microsoft Learn. The i915 limits are from
`i9xx_fs.h`, whose sources are pinned in the PS 1.1 plan.

| | ps_2_0 | i915 | Consequence |
|---|---|---|---|
| Arithmetic slots | 64 | 64 | Expansions (pow, nrm, sincos, lrp, crs, abs, m4x4 and the rest) can overflow: the shader is refused at create and logged, never drawn wrong |
| Texture slots | 32 | 32 | One to one |
| Dependent reads | 4 levels | 4 phases | One to one; texld from r is a new phase |
| Temporaries | r0-r11 | R0-R15, U0-U3 | 4 R and 4 U (U lost across phases) left for expansions |
| Constants | c0-c31 | 32 | None left over. An expansion that needs a literal uses the swizzle's ZERO and ONE where it can; otherwise the shader needs a free constant slot, or is refused |
| Texture coordinates | t0-t7 | T0-T7 | One to one |
| Colours | v0, v1 | T8, T9 | v1's xz/xw/xzw reads are the decl erratum: move first |
| Samplers | s0-s15 | 16 in the program; hardware maps **to verify** (8 recalled) | Samplers remapped to the hardware's, refused past them |
| Source modifiers | negate | negate per channel | One to one |
| Swizzles, masks, saturate | | arbitrary swizzle with ZERO/ONE, write mask, saturate | One to one |
| texld, texldp, texldb, texkill | | TEXLD, TEXLDP, TEXLDB, TEXKILL (four channels) | One to one; texkill on xyzw matches 2.0 |
| oDepth | | OD | To check against the depth path |
| Precision | at least fp24 | fp32 recalled, **not measured** | The plan's risk list already names it |

The shared parser (`velocity9x/shader9.h`, `v9x_sm_parse`) already turns
ps_1_x and ps_2_0 into one instruction list, and `vi_ps20.c` lowers that
list. A Gen3 lowering takes the same list, so 1.1-1.4 under DDI 9 come
with 2.0, as premise 2 needs.

## What DDI 9 asks of an engine

Seen on the Oland in steps 1-4 (`ddi9-on-win9x.md`, the step 1
decisions). Most of it is engine-neutral and already in the core; per
engine:

- `V9X_D3D_ENGINE_OPS.ddi9`, set.
- `texture_level`: DirectX 9 lightweight mip-maps arrive as the chain's
  top alone and the engine places the levels
  ([`2026-12-07-ddi9-lightweight-mipmaps.md`](../decisions/2026-12-07-ddi9-lightweight-mipmaps.md)).
  Gen3 places mip chains its own way; how a lightweight chain fits that
  is step G1's question.
- What the debug runtime names, one item a run. That is how the Oland's
  stream offsets, dynamic textures, scissor and FOGINFVF were found. Most
  are now set for every DDI 9 engine.

## Steps

Each step: host first where it can be, then the netbook
(MICHAEL-NETBOOK, 10.0.1.6; restart with `reset`). A decision record per
step, and a commit on main.

- **G1. DDI 9 on Gen3, shaders unchanged.**
  - Set `ddi9`; answer `texture_level` for lightweight chains; claim PS
    1.1 as now.
  - Gate:
    - V9XD9's fixed-function rows (Draw, Scissor, Depth, and the PS 1.x
      rows the runtime then sends) on the netbook;
    - V9XD32 at DDI 8 unchanged;
    - 3DMark 2001 SE still at DDI 8;
    - the debug runtime with no complaint.
- **G2. The lowering, host: straight-line 2.0** (`i9xx_ps20.c`).
  - Arithmetic, texld on 2D, the constant table, inputs t0-t7, v0 and v1,
    oC0.
  - Held per pixel to the shared interpreter in the fragment-program
    model, as `vi_ps20.c` is in the GCN model. The model gains what 2.0
    needs and 1.1 did not.
- **G3. The lowering, host: the rest of 2.0 and 1.x.**
  - texldp and texldb, cube and volume samplers, texkill, oDepth.
  - The expansions within 64 arithmetic slots.
  - The sampler remap.
  - 1.2-1.4 through the same list.
  - Refusals counted: over 64 slots, no constant left, too many samplers.
- **G4. draw_shader9 on Gen3, and the claim.**
  - The wide vertex (eight sets, two colours, fog) into Gen3's vertex
    format.
  - Samplers, constants and the program cache.
  - Claim PS 2.0 at DDI 9 on Gen3.
  - Gate on the netbook:
    - V9XD9's Ps20, Ps14, Ps13 and Contexts rows pass;
    - the rows Gen3 does not claim say SKIP;
    - V9XD32 passes;
    - 3DMark 2001 SE (DDI 8) unchanged;
    - the debug runtime takes PS 2.0.
- **G5. The other Gen3 machines.** The GMA 900 (M-8Z30ST), the G31
  (M-XE3N3X) and the GMA 3150 (TOMMO33), by their owners' remote help.

## Progress

- 2026-12-07: G1 done.
  [`2026-12-07-gen3-ddi9.md`](../decisions/2026-12-07-gen3-ddi9.md).
  - The DX9 runtime gets DDI 9 on the netbook.
  - Lightweight mip chains are placed as Gen3 trees; before that fix
    they sampled level 0 (V9XD9 `Mip9`, which passes on the Oland too).
  - V9XD9 and V9XD32 pass.
  - Not run: 3DMark 2001 SE at DDI 8, the debug runtime.
- 2026-12-07: G2 done on the host.
  [`2026-12-07-gen3-ps20-straight-line.md`](../decisions/2026-12-07-gen3-ps20-straight-line.md).
  - `i9xx_ps20.c` lowers straight-line ps_2_0 (arithmetic, texld,
    texldp, texldb, texkill), held to the shared interpreter in the
    fragment-program model.
  - The model now starts temporaries at a poison value, not zero.
  - Expansions, oDepth and 1.x are refused until G3.
- 2026-12-07: G3 cut in two; G3a done on the host.
  [`2026-12-07-gen3-ps20-rest-of-2-0.md`](../decisions/2026-12-07-gen3-ps20-rest-of-2-0.md).
  - At DDI 9 ps_1_2-1_4 go to the 2.0 table, so Gen3 must lower them
    too (G3b, next).
  - G3a: lrp, pow, nrm, crs, sincos (a half-angle series from
    D3DSINCOSCONST1/2, about 1e-3), the m#x# macros, oDepth, and the
    shader's samplers on Gen3's eight units in declaration order.
- 2026-12-07: G3b done on the host.
  [`2026-12-07-gen3-ps1x-on-the-2-0-path.md`](../decisions/2026-12-07-gen3-ps1x-on-the-2-0-path.md).
  - ps_1_2-1_4 through the same lowering: modifiers, shifts and the
    ±max1x hold, co-issue, the phase, every 1.2-1.3 texture instruction,
    1.4's texld, texcrd and texdepth; C8-C25 the lowering's own.
  - test_vi_ps20's 1.x set passes; eight mutations caught.
- 2026-12-07: G4 done (G4a on the host, G4b on the netbook).
  [`2026-12-07-gen3-ps20-draw.md`](../decisions/2026-12-07-gen3-ps20-draw.md).
  - Gen3 claims PS 2.0 at DDI 9. V9XD9's Ps20, Ps14, Ps13, Contexts
    and Vs20Outputs rows pass, and V9XD32 passes.
  - The runtime first disabled the HAL: a PS 2.0 part may not publish
    POW2 alone. Gen3 now samples one level of any edges, clamped
    (NONPOW2CONDITIONAL). A new V9XD9 row, Npot9, passes on Gen3 and
    on the Oland.
  - The debug runtime takes the claim. 3DMark 2001 SE (DDI 8) runs to
    its score.
  - Next: G5.
- 2026-12-07: 3DMark03 on the netbook, in three steps outside this plan:
  - DXT
    ([`2026-12-07-gen3-dxt.md`](../decisions/2026-12-07-gen3-dxt.md));
  - framebuffer alpha
    ([`2026-12-07-gen3-framebuffer-alpha.md`](../decisions/2026-12-07-gen3-framebuffer-alpha.md));
  - depth in the DVMT pool
    ([`2026-12-07-gen3-depth-in-pool.md`](../decisions/2026-12-07-gen3-depth-in-pool.md)).

  It draws Game Tests 1-3, then cannot get a depth-stencil surface. Game
  Test 1 looks wrong.

  **Paused for the next release** (Michael, 2026-12-07); G5 is paused with
  it.

- 2026-12-29: four of the 5f groups, outside this plan.
  [`2026-12-29-gen3-dx9-states.md`](../decisions/2026-12-29-gen3-dx9-states.md).
  - Blending, biases, sampler (4x anisotropy) and volumes claimed at DDI 9;
    V9XD9's Blend9, Bias9, Sampler9 and Volume9 pass on the netbook.
  - Not claimed: two-sided stencil, point size and sprites, sizes over 2048.

## Not in this plan

- PS 2.0a/2.b, PS 3.0, vertex shaders, Gen4.
- The rest of the 5f caps (two-sided stencil, points, sizes): PS 3.0's
  list, not 2.0's. Each could follow on Gen3 as its own small step.

## Risks

- The fragment program's precision is not measured.
- Real ps_2_0 programs near 64 arithmetic slots may not fit once
  expanded. Which titles that hits is unknown until one runs.
- The netbook's `reset` blue-screened twice in November
  ([`../issues/2026-11-14-netbook-fatal-exception-0e-at-agent-reset.md`](../issues/2026-11-14-netbook-fatal-exception-0e-at-agent-reset.md)):
  a power-cycle by Michael then.
