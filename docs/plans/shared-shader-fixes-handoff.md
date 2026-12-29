# Handoff: the shader fixes of 2026-12-29, and what is left of them

Date: 2026-12-29. Status: open, for whichever session works on pixel shaders
next. Written at Michael's request; it stands without the conversation it came
from. The RTX 3080's own list is [nvidia-ga102-dx8-dx9.md](nvidia-ga102-dx8-dx9.md).

Three fixes went into code every card shares, all found on the RTX 3080 and
all on `main`. A branch cut before them needs a merge of `main` to have them.

## 1. Stage 0's alpha (`02b2c3e15`)

**Fault.** One texture stage is drawn as DirectX 5's texture blend. That blend
cannot state every alpha a DirectX 7 or 8 program sets, and the core drew the
nearest one and said nothing. Max Payne's hidden health figure showed, its
comic strips were covered, and Hitman 2 and Hitman: Codename 47 had wrong fog,
shadows and text ([record](../issues/2026-12-28-rtx3080-first-games-faults.md)).

**Fix.** `v9x_d3d_state_stage0_alpha_lost` (`d3d_state.c`) says when the blend
gives another alpha than asked. `v9x_d3d_ps_fixed_tokens` (`d3d_core.c`) then
has the stage drawn by its own ps.1.1 program, when all of these hold: a blend
or the alpha test is on, stage 0 has a texture, no colour key is on, and the
engine has `draw_shader`. Tests: `test_stage0_alpha_lost` in
`tests/host/test_d3d_state.c`.

| Colour | Alpha asked for | The blend gives | Goes to the program |
|---|---|---|---|
| texture (DECAL) | texture x vertex, vertex, off, any other | the texture's | yes |
| texture x vertex | texture x vertex, texture, vertex | the same | no |
| texture x vertex | any other (complement, add, ...) | the texture's or both | yes |
| texture x vertex | off | the texture's | **no, left wrong** |
| texture over vertex | anything but the vertex's | the vertex's | yes |
| vertex | the texture's, or both multiplied | `color_input` engines: right; others: no texture bound | **no, left wrong on the others** |

**Who has it.** Engines with `draw_shader`: `d3d_eg.c`, `d3d_ga102.c`,
`d3d_hsw.c`, `d3d_i9xx.c`, `d3d_nv50.c`, `d3d_svga.c`, `d3d_vi.c`. Run so far:
the RTX 3080 (games, the owner's eye) and the HD 4600 (release probes only).

### Left to do

1. **Run it on the others:** Evergreen, GCN, Gen3, GeForce 210 and VMware.
   V9XD32 has no row for it. One is wanted: a blended quad for each line of the
   table, judged by its colour. The host test covers only the decision.
2. **MODULATE with the alpha op disabled.** Direct3D passes the vertex's alpha
   on; we use the texture's when it has one. Left alone because it is a common
   setting and the program path gathers vertices on the CPU, which may cost an
   engine with hardware T&L. Cheapest fix to try: have
   `v9x_d3d_state_stage0_alpha_diffuse` answer 1 for it, for the engines that
   read that flag.
3. **The vertex's colour with the texture's alpha** (Madagascar's footprints,
   GitHub issue 50) where `color_input` is 0: the RTX 3080 (`d3d_ga102.c:77`),
   Gen3 (`d3d_i9xx.c:241`) and the GeForce 210. The program can draw it; nothing
   sends it there.
4. **Engines without pixel shaders** still draw the nearest alpha. For a decal
   with the vertex's alpha alone, `d3d_rs690_map.c`, `d3d_rv280_map.c`,
   `d3d_nv34_map.c` and `d3d_svga_map.c` read `texture.alpha_diffuse`;
   `d3d_r6_map.c` reads it for MODULATE only. No other engine reads it, and
   none can state texture x vertex for a decal.
5. **Colour-keyed draws** keep the old blend: the program knows no key.

## 2. Frames shown in a window at DDI 8 (`7c923494b`)

Not a shader fix, but every card given DirectX 8 needs it. The runtime marks
the copies that show a frame, the Blt callback declined marked copies, and the
CPU copied each frame ([record](../issues/2026-12-29-ddi8-windowed-presents-by-the-cpu.md)).
Run on the RTX 3080 and the HD 4600. **Any frame rate measured in a window on a
DDI 8 card before this commit is of the CPU's copy, not of the card.**

## 3. Culling under pixel shaders

Draws through a shader ignored the cull mode on every card
([record](../issues/2026-12-29-rtx3080-dragothic-archers-covered.md)). Fixed in
the core and in the three engines that read vertices in place. Left to do: run
V9XD9's `Cull9` on Haswell, V9XD32's `Cull` on the rest. A GCN Radeon (the
t630) ran both right on 2026-12-30.

## Tools

- `V9XTRACE -grab:1x3` while the program runs, then
  `python -I tools/diag/drawlog.py V9XDRAW2.BIN --stages`: every draw of a frame
  with its stage operations, arguments, texture factor, first vertex's colours
  and textures. It names a fault of this kind in one capture. DirectX 8 and 9
  draws only; a DirectX 7 program records nothing.
- A one-frame grab (`1x1`) can miss, and the old file is then still there:
  compare the frame number it prints.
- The host reference for a program is `src/display32/d3d/d3d_ps11_ref.c`.
