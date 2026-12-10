# Pixel shaders 2.0 and 3.0 on Haswell (HD 4600)

Status: 2026-12-10, proposed; nothing built. Step 6 of
[`directx9c-shader-model-3.md`](directx9c-shader-model-3.md), started by
Michael once the Oland left the i5-4570. Follows
[`haswell-ddi8-pixel-shaders.md`](haswell-ddi8-pixel-shaders.md), whose
EU encoder (`hsw_ps11.c`), host model (`tests\host\hsw_eu_sim.c`) and
draw_shader this reuses, and [`gen3-ps20-pixel-shaders.md`](gen3-ps20-pixel-shaders.md),
whose order (DDI 9 first, then the lowering on the host, then the draw)
this keeps.

Starting point:
[`../probe/hd4600-main-a0d9f43f-2026-12-10/`](../probe/hd4600-main-a0d9f43f-2026-12-10/README.md).
Main passes every release probe on the HD 4600; V9XD9 passes at the DDI 8
fallback, PS 1.1.

## Goal

DirectX 9 pixel shaders 2.0, then 3.0, on the Gen7.5 engine, so the HD
4600 runs every V9XD9 row the Oland runs, drawn by the same shared core.
No vertex shaders: software vertex processing, as on the Oland
(premise 3 of the parent plan). DirectX 8 programs stay at DDI 8. Ivy
Bridge and Sandy Bridge follow on their owners' machines (H6). Speed is
not the goal.

## What exists

- **The shared core** (Oland, Gen3): DDI 9 handshake, `v9x_sm_parse` for
  ps_1_x to ps_3_0, the 2.0/3.0 shader table and constants
  (`d3d_ps9.h`), `V9X_R3D_SHADER9`, the D3DCAPS9 builder (`d3d_caps9.c`),
  scissor in the core, lightweight mip chains through `texture_level`.
- **Two lowerings of the same IR** to copy the shape of: `vi_ps20.c`
  (GCN, with flow control, held to the interpreter in `gcn_sim.c`) and
  `i9xx_ps20.c` (Gen3, straight line).
- **On Haswell:** PS 1.1 kernels in SIMD8 Align1 (`hsw_ps11.c`, register
  map in its head), `hsw_eu_sim.c`, `draw_shader` with the 28-float wide
  vertex, kernel slots in `v9x_intel_hsw_pipe_kernel_slot`, and DDI 8.
  The engine table has no `ddi9`, `draw_shader9` or `texture_level`.

## The fit

| | ps_2_0 / ps_3_0 | Gen7.5 EU, SIMD8 | Consequence |
|---|---|---|---|
| Arithmetic | 64 / 512+ slots | no fixed limit; kernel size is ours | Slots per kernel bounded by the kernel region, not the ISA. 512-slot 3.0 needs a larger region than PS 1.1's slots (H4) |
| Temporaries | r0-r11 / r0-r31 | 128 GRFs, one register a channel per component | 32 temps x 4 = 128 registers: 3.0's full set does not fit beside inputs. Allocate live temps only, refuse past the file (H3) |
| Constants | c0-c31 / c0-c223, i, b | push constants (CURBE) or a constant buffer | 2.0's 32 fit pushed; 3.0's 224 need a pulled buffer (sampler LD / data port), H5 |
| Inputs | t0-t7, v0, v1 / v0-v9 by semantic | SF/SBE attributes, interpolated by the PLN | Eight sets plus two colours from the wide vertex; 3.0 semantics mapped as the Oland does |
| Samplers | s0-s15 | 16 binding table / sampler state entries | One to one, if the binding table grows from today's stages |
| texld, texldp, texldb, texldl, texldd | | SAMPLE, SAMPLE_B, SAMPLE_L, SAMPLE_D messages | texldp divides first; dsx/dsy from the quad's subspans (Align1 regioning) |
| texkill | | the pixel mask (discard) | as PS 1.1's g99 path |
| oDepth | | source depth in the render target write | as PS 1.1's depth export, if present; otherwise H3 |
| Flow control (3.0) | if/else, loop, rep, break, call, predication | IF/ELSE/ENDIF, WHILE/BREAK/CONT, per-channel masks | Structured flow maps directly; the EU model must gain the mask stack (H5) |
| vPos, vFace | | the thread payload's X/Y and the facing bit | H5 |

Every row's Gen7.5 side is **recalled** from the PRM and Mesa's i965
backend, not yet checked against `hsw_ps11.c`'s choices. Each step
settles its rows on the host model first.

## Steps

Each step: host first where it can be, then the 4570 (10.0.1.254, restart
with `reset`). A decision record a step, and a commit on main.

- **H1. DDI 9 on Haswell, shaders unchanged.**
  - Set `ddi9` on the Haswell table only; place lightweight mip chains as
    Haswell trees and answer `texture_level`, as Gen3's G1 did.
  - Gate on the 4570: V9XD9 at DDI 9 with PS 1.1 (Draw, Scissor, Line9,
    Mip9, Npot9 pass; unclaimed rows SKIP); V9XD32 unchanged; the debug
    runtime with no complaint.
- **H2. The lowering, host: straight-line 2.0** (`hsw_ps20.c`).
  - Arithmetic, texld on 2D, the constant table, t0-t7, v0, v1, oC0.
  - Held per pixel to the shared interpreter in `hsw_eu_sim.c`, with the
    corpus `test_vi_ps20` already uses.
- **H3. The lowering, host: the rest of 2.0 and 1.x.**
  - texldp, texldb, cube and volume samplers, texkill, oDepth, the
    expansions, register allocation for temps, 1.2-1.4 through the same
    list (premise 2).
- **H4. draw_shader9 on Haswell, and the PS 2.0 claim.**
  - The wide vertex into SBE, binding table and samplers for 16 units,
    the kernel region and its cache.
  - Gate on the 4570: V9XD9's Ps20, Ps14, Ps13, Contexts and Vs20Outputs
    rows pass; V9XD32 passes; the debug runtime takes PS 2.0.
- **H5. PS 3.0.**
  - The EU model gains structured flow control and its masks; the
    lowering gains if/loop/rep/break/call/predication, dsx/dsy,
    texldl/texldd, vPos/vFace, 224 constants pulled, 512 slots.
  - The 5f slices on Haswell (blend ops, bias, sampler, sizes, stencil,
    volumes, points), each with its V9XD9 row, then the claim.
  - Gate: every V9XD9 row the Oland passes.
- **H6. Ivy Bridge and Sandy Bridge.** Gen7's encoding differences and
  Gen6's MRFs as the PS 1.1 work found; by their owners' remote help.

## Progress

- 2026-12-10: H1 done.
  [`2026-12-10-haswell-ddi9-h1.md`](../decisions/2026-12-10-haswell-ddi9-h1.md).
  - The DX9 runtime gets DDI 9 on the HD 4600 at PS 1.1; Scissor now
    passes.
  - Lightweight mip chains placed as Haswell trees; Mip9 passes.
  - V9XD32 passes; the debug runtime has no complaint.
  - Not run: 3DMark 2001 SE at DDI 8.
- 2026-12-10: H2 done on the host.
  [`2026-12-10-haswell-ps20-straight-line.md`](../decisions/2026-12-10-haswell-ps20-straight-line.md).
  - `hsw_ps20.c` lowers straight-line ps_2_0 (arithmetic, texld,
    texldp, texkill, negate and abs, _sat) to SIMD8 kernels, held to the
    shared interpreter in the EU model on eight pixels.
  - Inputs are interpolated where they are read, leaving room for
    r0-r11 and 32 pushed constants.
  - texldb, cube and volume, the expansions, oDepth and 1.x are refused
    until H3.
- 2026-12-10: H3 cut in two as Gen3's G3 was; H3a done on the host.
  [`2026-12-10-haswell-ps20-rest-of-2-0.md`](../decisions/2026-12-10-haswell-ps20-rest-of-2-0.md).
  - All of ps_2_0: texldb (sample_b, bias first), cube and volume
    samplers, lrp, pow, nrm, crs, sincos (the EU's), the m#x# macros,
    oDepth in a five-register write.
  - Three hardware inputs are recalled, not read or measured: sample_b's
    type and order, SIN/COS's function codes, the depth's place in the
    write. H4 meets them on the card.
- 2026-12-10: H3b done on the host.
  [`2026-12-10-haswell-ps1x-on-the-2-0-path.md`](../decisions/2026-12-10-haswell-ps1x-on-the-2-0-path.md).
  - ps_1_2-1_4 lowered on the same path: modifiers, shifts and the
    +-max1x hold, co-issue, the phase, every 1.2-1.3 texture instruction,
    1.4's texld, texcrd and texdepth.
  - Gen3's 1.x set of sixteen programs, plus two, matches the
    interpreter; ten planted bugs caught.
- 2026-12-10: H4 done on the 4570.
  [`2026-12-10-haswell-ps20-draw.md`](../decisions/2026-12-10-haswell-ps20-draw.md).
  - PS 2.0 claimed at DDI 9. V9XD9 passes: Ps20, Ps14, Ps13, Contexts,
    Vs20Outputs and every Depth case. V9XD32 passes; the debug runtime
    has no complaint.
  - The workload's wide9 form (eleven attributes, sixteen samplers, a
    four-row VUE); kernels spanning several 4 KB cache slots; oDepth
    by the WM's computed depth mode.
  - Not measured on the card: sample_b, SIN/COS, a multi-slot kernel.
- 2026-12-10: H5 cut into slices, as the Oland's step 5 was (the parent
  plan's 5a-5f):
  - H5a: ps_3_0 straight-line, inputs by semantic, 2.0's registers.
  - H5b: flow control and predication: if/else, loop/rep with aL,
    break(c/p), call/label/ret, setp, i# and b#. The EU model gains IF,
    ELSE, ENDIF, WHILE, BREAK and the channel-enable stack.
  - H5c: vPos and vFace from the thread payload.
  - H5d: texldl, texldd, dsx/dsy, v#[aL].
  - H5e: c32-c223 (pulled, as 224 constants do not fit the push block)
    and r12-r31 (allocated as used); 512 slots.
  - H5f: the PS 3.0 caps list on Haswell (blend op and factor, depth
    bias, sampler, sizes, stencil, volumes, points), each with its V9XD9
    row, then the claim.
  - The card checks the SM3 rows under a measurement HAL that claims PS
    3.0, as the Oland's did; one such run once H5a-H5e are on the host,
    not one a slice.
- 2026-12-10: H5a done on the host.
  [`2026-12-10-haswell-ps30-straight-line.md`](../decisions/2026-12-10-haswell-ps30-straight-line.md).
  - ps_3_0 within 2.0's instructions and registers; each v0-v9 read
    from the attribute its dcl semantic names (COLORk k, TEXCOORDk
    2 + k), the slots the core fills by semantic for 3.0.
  - Not on the card yet (above).
- 2026-12-10: H5b done on the host.
  [`2026-12-10-haswell-ps30-flow-control.md`](../decisions/2026-12-10-haswell-ps30-flow-control.md).
  - The EU's IF/ELSE/ENDIF/WHILE/BREAK in the encoder and the model
    (channel enables, frames, loops found from their WHILE).
  - The lowering: b# and loop counts decided at build (i#/b# in the
    kernel's description), dynamic ifs, breaks and predication on f0.1,
    uniform loop counts in g121, p0 in g117-g120, calls inlined.
  - The Oland's 5b set and fxc's Sm3Flow match the interpreter; seven
    planted bugs caught, two equivalents explained.
- 2026-12-10: H5c done on the host.
  [`2026-12-10-haswell-ps30-vpos-vface.md`](../decisions/2026-12-10-haswell-ps30-vpos-vface.md).
  - vPos from the payload's subspan X/Y words plus V-immediate offsets,
    vFace from g0.0 bit 15 (both recalled from Mesa); the model gained
    typed regions, V immediates and integer add/and.
  - The Oland's 5c set and fxc's Sm3VposVface match the interpreter,
    front and back; six planted bugs caught.
- 2026-12-10: H5d done on the host.
  [`2026-12-10-haswell-ps30-lod-derivatives.md`](../decisions/2026-12-10-haswell-ps30-lod-derivatives.md).
  - Fine dsx (Align1 <2;2,0>) and dsy (Align16 zwzw - xyxy); texldl as
    sample_l; texldd as sample_d on 2D only; aL per loop level in g125;
    v#[aL] by compare and predicated pln over the declared inputs.
  - The Oland's 5d set and fxc's Sm3LodDeriv match the interpreter;
    twelve planted bugs caught.
- 2026-12-10: H5e cut in two, H5e1 done on the host.
  [`2026-12-10-haswell-ps30-registers.md`](../decisions/2026-12-10-haswell-ps30-registers.md).
  - H5e1: c# read packed into the push block's 32 slots; r0-r31 into
    g42-g89's twelve blocks by live range. More of either is refused.
  - H5e2: constants pulled from a per-draw buffer, for programs reading
    more than 32 (V9XD9's Sm3Constants and Sm3Long).
  - Spilling temporaries (thirteen or more live) is not planned yet.
- 2026-12-10: H5e2 done, and the PS 3.0 measurement run.
  [`2026-12-10-haswell-ps30-pulled-constants-and-card.md`](../decisions/2026-12-10-haswell-ps30-pulled-constants-and-card.md).
  - Constants past the 32 slots pulled by ld from a per-slot 256 x 1
    float surface at binding table entry 17.
  - On the 4570 under a measurement HAL claiming PS 3.0: Sm3Outputs,
    Sm3Flow, Sm3VposVface, Sm3Constants and Sm3Limits pass. Sm3LodDeriv
    (derivatives) and Sm3Temps (3-4 steps off) fail, unexplained; the
    512-slot Sm3Long kernel (46,484 dwords) is past the 16,352-dword
    kernel area.
  - Claiming PS 3.0 also needs MASKZ in Haswell's misc caps (H5f).
  - Next: H5e3, the three failing rows: a probe for Sm3LodDeriv's
    derivatives and for Sm3Temps' temporaries, then kernel size
    (inputs kept, results in place, Align16 mad, or a larger area).
- 2026-12-11: H5e3 done.
  [`2026-12-11-haswell-ps30-probes-vpos-and-density.md`](../decisions/2026-12-11-haswell-ps30-probes-vpos-and-density.md).
  - Sm3Temps was right all along: the row's ±0.01 was narrower than an
    R5G6B5 step. The row now allows one step of the channel.
  - Sm3LodDeriv: vPos's x and y offsets were swapped within each
    subspan, from a V immediate into a D destination; into UW, as
    Mesa's, it passes, and with it v0[aL], texldl and texldd on the card.
  - Kernels: results in place, pulled constants read where loaded,
    inputs kept across instructions, the three-source mad. The 512-slot
    program fits (11,724 of 16,352 dwords).
  - Next: H5f.
- 2026-12-11: H5f, five of seven bits.
  [`2026-12-11-haswell-ps30-caps-h5f.md`](../decisions/2026-12-11-haswell-ps30-caps-h5f.md).
  - Claimed, each after its V9XD9 row passed on the 4570: BLEND,
    BIAS, SAMPLER, SIZE (4096 sides, 13 levels) and POINT.
  - H5f5 done the same day: volumes, VOLUMEBLT placing each slice through
    a new `volume_slice` engine op; Volume9 passes.
    [`2026-12-11-haswell-ps30-volumes-h5f5.md`](../decisions/2026-12-11-haswell-ps30-volumes-h5f5.md).
  - H5f4 done the same day: D24S8 as Z24X8 plus a separate W-tiled
    plane, two-sided, clears; Stencil9 and V9XD32 T24 pass.
    [`2026-12-11-haswell-ps30-stencil-h5f4.md`](../decisions/2026-12-11-haswell-ps30-stencil-h5f4.md).
    MASKZ added beside it, for the claim.
  - H5f7, the claim, tried the same day and not committed. With the whole
    list claimed (boot 468), PixelShaderVersion read 3.0, then V9XD9
    stopped in Point9's shader sprite case: the draw and GetBackBuffer
    returned, the lock never did, and V9XD32 then stalled at
    DirectDrawCreate (the engine hung, by the look of it). The same case
    passes with PS 2.0 claimed (boots 464, 467), and the boot 459
    measurement HAL, which claimed the list before H5f, ran V9XD9 to
    its end. Evidence `docs/probe/haswell-ps30-h5f-2026-12-11/*-run7-*`.
    - Investigated the same day: four later runs (boots 470-471), three
      of them the same HAL file, pass every row with the claim, and
      V9XD32 passes. The stop does not reproduce; the run's first exec
      had dropped on the transport, which may have overlapped the two
      programs. Claim committed.
      [`2026-12-11-haswell-ps30-claimed-h5f7.md`](../decisions/2026-12-11-haswell-ps30-claimed-h5f7.md).
  - H5 done. Next: H6.
  - 2026-12-11: framebuffer alpha and L16 added; 3DMark03 completes on
    the 4570, 766 3DMarks
    ([`2026-12-11-haswell-3dmark03.md`](../decisions/2026-12-11-haswell-3dmark03.md)).
  - **H6 parked, 2026-12-11.** No Ivy Bridge or Sandy Bridge IGD is
    reachable. M-NZHWBR (HD 3000) and M-P2BQPT (HD 4000) are online,
    but each has an add-in card fitted that hides the IGD. M-Z2T02D
    (HD 2500), M-ZJQ2DX (HD 4000 mobile) and M-C71087 (HD 4000) are
    offline. Resume when one of them boots on its IGD.
  - Left:
    - H5f4, stencil. A separate W-tiled stencil buffer beside a Z24X8
      depth.
      - `stencil_bits` 8 publishes D24S8; create_depth places Z24X8 in
        Y tiles, then an 8-bit plane, pitch whole 64 bytes, rows whole
        64, on a 4 KB boundary (Mesa allocates its W-tiled stencil
        untiled to the kernel).
      - 3DSTATE_STENCIL_BUFFER (Haswell: DW1 31 enable, pitch at twice
        the width less one, as Mesa's Gen7 code notes; DW2 the
        address); 3DSTATE_DEPTH_BUFFER's stencil write enable.
      - DEPTH_STENCIL_STATE DW0-1: test, functions, the ops front and
        back, double-sided, masks; COLOR_CALC_STATE DW0 the references.
      - Clears that name the stencil as draws writing the reference.
      - V9XD9's Stencil9 and V9XD32 T24 on the card.
    - Then MASKZ and the PS 3.0 claim (H5f7).

## Not in this plan

- Vertex shaders (parent step 5).
- SIMD16 dispatch, or any speed work.
- Gen4/G4x.

## Risks

- The PS 1.1 kernels fit fixed slots; 3.0's 512 slots and pulled
  constants change the kernel and constant layout every draw uses, so H4
  and H5 touch the PS 1.1 path too. V9XD32 T19 is the guard.
- A wedged render engine makes `reset` hard-lock the 4570: ask Michael
  for a power cycle after an RCS hang, not `reset`.
- Precision: the EU is fp32, above ps_2_0's fp24; no risk known, not
  measured.
