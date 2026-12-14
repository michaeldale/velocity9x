# OpenGL lighting on the CPU path

Date: 2026-12-14. Status: decision 1 taken (on every card at once,
Michael, 2026-12-14); steps 1-3 done 2026-12-14 (the evaluator,
host-tested against the reference; the CPU path lighting every vertex
the capture leaves, with facing for two-sided triangles; V9XGLP's six
Lit scenes 48 of 48 on the i5-4570 through both paths and on the GMA
950 netbook, which read 0 of 40 before). Step 4 in part: 3D Flying
Objects in colour on both machines; Tux Racer and the per-vertex cost
not yet. Decision 2 owed (end).

**Parked 2026-12-14 (Michael: "record lighting plan for later").** The
code is on main (`43083767`, `650a83dc`, probe `5dd3a665`) and on by
default on every card; a test build is with the GitHub issue 49
reporter (GMA 950, `5dd3a665`). Left for when it is picked up:

1. Step 4's rest: Tux Racer on the HD 4600 and the netbook, checking in
   V9XGL.LOG that nothing the T&L capture drew moved to the CPU path;
   the per-vertex cost on the netbook (`V9X_GL_PRIM_PROF_TRANSFORM`).
2. The thin vertical streaks on 3D Flying Objects' waving flag, seen on
   both the HD 4600 and the GMA 950: compare with another driver (a
   software renderer or a stock driver) before calling them ours.
3. The issue 49 reporter's result on the HP 530.
4. Step 5: the README's "Lighting runs on the HD 4600 only" and the
   OpenGL lighting lines changed to what was measured; the next release
   checks' V9XGLP `LitResult` now expected `match` on every card that
   runs OpenGL.
5. Decision 2: two-sided lighting in the HD 4600's T&L kernel.
6. Not measured: any other family (ATI, NVIDIA, Matrox, S3, 3dfx) with
   the CPU lighting; COLOR_MATERIAL on the back face only (the key
   applies colour material to both faces or neither); specular on the
   back face when only the back material has it (the key's SPECULAR
   flag reads the front material).

## Step 3 record (2026-12-14)

V9XGLP gained a sixth Lit scene, `TwoSided` (red front material, blue
back, every other sample drawn clockwise, back samples judged with the
back material and the normal reversed), and a `/notnl` switch that sets
`V9XGL_TNL=0` for the whole run. ICD and probe built from the step 2
tree (`650a83dc-dirty`, the probe change being the dirt)
([evidence](../probe/opengl-cpu-lighting-2026-12-14/)):

| Machine | Run | LitMatched | Before |
|---|---|---:|---|
| i5-4570, HD 4600, boot 498 | default (T&L where it can) | 48 / 48 | 40 / 40 (no TwoSided scene) |
| i5-4570 | `/notnl` (every Lit scene on the CPU) | 48 / 48 | not run |
| GMA 950 netbook, boot 426 | default (no T&L on Gen3) | 48 / 48 | 0 / 40, every sample white (1.7.0 checks) |

The 4570's ICD log shows 247 T&L batches in the default run and 3 in the
`/notnl` one (the probe's own T&L A/B section turns T&L back on).
`TnlResult=differ` on the 4570 is the same 1,800 pixels, worst channel
9, as the 1.7.0 release check and the October step 4 run: not new.

3D Flying Objects on the netbook draws the four-colour flag
([screenshot](../probe/opengl-cpu-lighting-2026-12-14/gma950-netbook-flying-objects-zoom.png)),
with the same thin streaks on its waving part as on the 4570, so they
come from the shared code or the program, not either engine; not looked
into. Both machines keep the new ICD.

## Why

The ICD computes OpenGL lighting (2.13) in one place: the T&L kernel
(`v9x_gl_lighting_tnl`, gl_light.c, drawn by the HD 4600's vertex
shader). A lit primitive that does not go there is drawn by the CPU
path (`v9x_gl_prim_cpu_vertex`, gl_prim.c) in the current colour,
unlit. That happens:

- on every card without a T&L draw: every chip but the HD 4600
  (`tnl allowed=0`, e.g. the GMA 950). The README says "Lighting runs on
  the HD 4600 only";
- on the HD 4600 whenever the kernel's key cannot express the draw:
  two-sided lighting (`v9x_gl_lighting_expressible`), flat shading, a
  unit-0 texture matrix, polygon offset, two texture units, a texture q
  other than 1, the shader draw, points and lines (`tnl_capture`,
  gl_prim.c).

Found by [issue 49](https://github.com/michaeldale/velocity9x/issues/49):
the Windows 98 screen saver 3D Flying Objects colours its flag by
`glMaterialfv` and lights alone, with two-sided lighting, and draws it
white on the GMA 950 and on the HD 4600 alike
([record](../issues/2026-12-14-gl-flying-objects-unlit.md), cause
measured: `why=0x400`). Any GL 1.1 program that lights without
`glColor` is drawn white the same way; one that also sets colours is
drawn in its unlit colours.

## What exists to build on

- **The state.** gl_light.c (pure, host-tested in test_gl_light.c)
  holds lights, light model, materials (front and back) and colour
  material, with every error, and maps them to a T&L key and constants
  (`v9x_gl_lighting_tnl`): eye-space light positions and directions,
  the normal matrix (inverse transpose of the model-view's 3x3),
  material sources.
- **The oracle.** `v9x_r3d_tnl_ref_vertex` (src/display32/r3d/
  r3d_tnl_ref.c, host only, uses libm) evaluates the same key and
  constants per vertex, GL 1.1 model included, and already does
  two-sided lighting: the back colour from the negated normal and the
  back material (`V9X_R3D_TNL_TWO_SIDED`, `back_color`). test_gl_light.c
  and test_d3d_tnl.c check against it.
- **The probe.** V9XGLP's Lit scenes (tools\diag\gl_probe_win32.c,
  `LitResult`) draw lit samples and compare each pixel with GL 1.1's
  equation in the probe's own code. Today they report `differ` on every
  card but the HD 4600 ("every sample shows unlit white").
- **A switch.** `V9XGL_TNL=0` keeps the HD 4600 off the T&L draw, so the
  same scene can be drawn by the CPU path and by the kernel on one
  machine and compared.

## Design

The CPU path lights each vertex with the inputs the T&L draw would
take, so the two cannot drift apart.

1. **Per primitive** (`v9x_gl_prim_begin`, when LIGHTING is on and the
   primitive is not captured): build the key and constants once with
   `v9x_gl_lighting_tnl`, as the T&L path does, into the pipeline.
   `glMaterial` between `glBegin` and `glEnd` already flushes
   (`v9x_gl_material_call`); it also marks the material constants
   stale, and the next vertex rebuilds only them.
2. **Per vertex** (`v9x_gl_prim_cpu_vertex`, which already has the eye
   position): the eye normal from the current normal through the
   normal matrix, normalised under NORMALIZE/RESCALE_NORMAL; then a new
   freestanding evaluator, `v9x_gl_light_vertex` in gl_light.c, gives
   the front colour into `color` and, under two-sided lighting, the back
   colour into a new `back_color` in `V9X_GL_VERTEX`. Colour material
   reads the current colour, as the key's material sources say.
   GL 1.1's model: specular added into the primary before texturing.
3. **The evaluator** mirrors `r3d_tnl_ref.c`'s lighting half, without
   libm: the ICD links no C runtime. `v9x_gl_light_sqrt` exists; the
   shininess and spot exponents need a pow (exp2 of y·log2 x on the x87,
   as `v9x_gl_prim_exp_negative` does for fog), with 0^0 = 1 and
   exponent 0 giving 1 (2.13.1). Tested against the reference with a
   tolerance of 1/512 per channel before the 8-bit pack.
4. **Facing** (two-sided only): `v9x_gl_prim_triangle` already computes
   the window area for culling, on both the fast path and after
   clipping. Back-facing (by `front_face`) takes `back_color`: the fast
   path re-packs the three `abi.color`s it copies; the clipped path
   chooses before `v9x_gl_prim_emit`. `v9x_gl_prim_lerp` interpolates
   `back_color` as it does `color`. Flat shading takes the provoking
   vertex's colour of the chosen face. Points and lines take the front
   colour (2.13.1: two-sided applies to polygons).
5. **The T&L gate.** Nothing changes for captured primitives: the HD
   4600 keeps the kernel wherever it can. A two-sided draw there now
   gets the CPU path's lighting instead of none. Back colours in the
   kernel's key are a separate, later change (decision 2).
6. **Cost.** Only lit, uncaptured primitives pay. The vertex count of
   such programs is small (screen savers, 1.1-era viewers, Tux Racer's
   menus); Quake 2, Half-Life and Quake 3 do not enable GL lighting.
   Measured per vertex with the pipeline's existing profile marks
   (`V9X_GL_PRIM_PROF_TRANSFORM`) on the netbook's 1.66 GHz Atom, where
   it costs most.

## Steps

1. **Evaluator.** `v9x_gl_light_vertex(key, constants, eye, normal,
   color0, front, back)` in gl_light.c, and its pow. Host test first,
   failing: random lights, materials, spot, attenuation, local viewer,
   colour-material modes, two-sided, against `v9x_r3d_tnl_ref_vertex`.
   Gate: build-host.
2. **Pipeline.** Key and constants per primitive; per-vertex lighting
   in `v9x_gl_prim_cpu_vertex`; `back_color` through lerp; facing in
   `v9x_gl_prim_triangle`; material changes inside begin/end. Host
   tests in test_gl_prim.c, written first: a lit triangle's emitted
   colours equal the evaluator's; a back-facing two-sided triangle takes
   the back material, front-facing the front; a clipped one interpolates
   the chosen face; flat shading; `glMaterial` between vertices lights
   the later ones only. The two-sided refusal in
   `v9x_gl_lighting_expressible` stays: the T&L key still cannot do it,
   and the CPU path now can. Gate: run-checks.
3. **Probe.** A sixth V9XGLP Lit scene, two-sided: a back-facing
   sample lit by the back material and the negated normal. Run V9XGLP
   on the 4570 twice, `V9XGL_TNL=0` and default (the two-sided scene
   goes to the CPU path in both), and on the GMA 950 netbook. Gate:
   `LitResult=match` on all three, where today the netbook reads
   `differ`.
4. **Programs.** 3D Flying Objects (`C:\V9XDIAG\SS3DFO.SCR` on the
   4570; copied to the netbook the same way): the four-colour flag, by
   screenshot. Tux Racer on the HD 4600 and the netbook, with V9XGL.LOG
   draw counts, to see that nothing captured moved to the CPU path. The
   per-vertex cost from step 6. Recorded in docs/decisions/.
5. **Reporter.** A test build for issue 49's GMA 950; the README's
   "Lighting runs on the HD 4600 only" lines changed to what was
   measured.

## Decisions owed

1. **Default on every card at once** (the dev driver takes no gates,
   per the standing rule), or first on the GMA 950 and the HD 4600 where
   it is measured, the rest as each family is run? Proposed: on every
   card, since today every lit program on them is wrong. **Decided
   2026-12-14 (Michael): every card at once.**
2. **Two-sided lighting in the HD 4600's kernel.** The CPU path covers
   it after step 2. Moving it onto the card (back colours in the key,
   facing in the kernel or the setup) is faster but a separate change
   to the vertex shader generator. Proposed: not now; revisit if a
   program that matters draws two-sided at volume.
