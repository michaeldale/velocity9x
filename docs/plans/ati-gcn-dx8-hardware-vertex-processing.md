# GCN: hardware vertex processing for DirectX 8

Status: proposed 2026-12-22, nothing built. Follows
[ati-gcn-hardware-vertex-processing.md](ati-gcn-hardware-vertex-processing.md),
which built it for DirectX 9 and left D3DCAPS8 at software processing.

## Why

DirectX 8 titles run with software vertex processing on GCN: 3DMark 2001
SE on the t630 (boot 72, main `fc5de1e3` code) showed "D3D Software" on
its loading screen and scored 1656 (recorded). The DX9 path now draws
every 3DMark03 shader and fixed-function draw on the GPU, with frames
that match the software path, and reads the runtime's buffers in place
([record](../decisions/2026-12-22-gcn-resident-vb-drawn-in-place.md)).
DX8 titles get none of it, because the claim and the draw are DX9's
only.

## What is already shared

- The vertex shader translator (`vi_vs.c`) and the reference interpreter
  take vs_1_1, which is all DX8 has.
- The vertex processing state (`d3d_vp.c`): streams, fetch, points and
  lines, compaction, draw splitting. Every DDI 8 context already has one.
- DX8 declarations are parsed (`v9x_vp_decl_parse_dx8`, from 3DMark 2001
  SE's own tokens: 40 shaders, eleven declarations, all on stream 0, no
  CONSTMEM, [record](../decisions/2026-12-21-gcn-hwvp-dx8-declarations.md)),
  and DX8's SETVERTEXSHADER already selects a declaration or an FVF.
- Fixed function on the GPU (`d3d_ffvs.c`, lighting, the DX7 transform,
  light and material records fed to the state, as DX8 sends them).
- Resident vertex and index buffers (`d3d_vbres.c`).
- With Phase 0's claim of VS 1.1 and hardware T&L, 3DMark 2001 SE showed
  "D3D Hardware T&L" and ran to its result window (boot 30): the DX8
  runtime takes the claim.

## What is missing

1. **The shader code.** DX8's CREATEVERTEXSHADER sends the declaration
   and the code in one record; `v9x_vp_create_shaders` keeps the
   declaration and skips the code ("step 4's"). Nothing answers
   `v9x_vp_current_func` for a DX8 handle, so no DX8 draw has a program.
2. **Constants in the declaration.** D3DVSD_CONST tokens carry values
   loaded into the constant registers when the shader is set. Counted,
   not kept. 3DMark 2001 SE sends none; other titles may.
3. **The draw's gate.** `v9x_d3d_vs9_draw` returns for a context without
   `ddi9`. DX8's draw records have DX9's layouts (DRAWPRIMITIVE,
   DRAWINDEXEDPRIMITIVE, SETSTREAMSOURCE, SETINDICES), but each is to be
   checked against what a DX8 title sends, not assumed.
4. **The pixel half.** The GPU vertex path draws through the DX9 pixel
   shader table (`v9x_d3d_ps9_table`, `draw_shader9_vs`). A DX8 context's
   ps 1.1-1.4 shaders are kept in the older table (`v9x_d3d_ps_table`,
   the engine's `draw_shader`). DX9's ps_1_1 already goes through the DX9
   table on GCN (`266c7624`), so the shaders translate; what is missing
   is a DX8 context's shaders reaching it. Fixed-function pixels already
   have a program for this path (`v9x_d3d_ff9_pixel_shader`).
5. **The claim.** D3DCAPS8 (GETD3DCAPS8 and the DX8 query) gets
   HWTRANSFORMANDLIGHT, VertexShaderVersion 1.1, MaxVertexShaderConst
   96 (DX8's vs_1_1 minimum), MaxStreams, MaxActiveLights,
   VertexProcessingCaps as DX9's, and the buffer DevCaps bits where the
   engine places buffers. Only where the engine has `draw_shader9_vs`
   and buffer ops: the Carrizo, as for the resident buffers. The
   Cezanne shares the draw and is not claimed until it is run.

## Steps

1. **Rows first.** V9XD32 already makes DX8 devices (`Direct3DCreate8`,
   the T17D3D8 rows). Add a hardware-vertex-processing mode, as V9XD9's
   `/hwvs`: a vs_1_1 quad (with a declaration constant), fixed-function
   transformed and lit quads, an indexed one from vertex and index
   buffers, a DISCARD-locked buffer drawn twice, a ps_1_1 quad under a
   vertex shader. Each compares pixels; they fail today, which is what
   says they test something.
2. **Code and declaration constants** kept per handle (`d3d_vp.c`, host
   tests with 3DMark 2001 SE's captured records).
3. **The gate opened** for DDI 8 contexts, the records checked against a
   DX8 trace (V9XPS.LOG and the DP2 log).
4. **The pixel half:** a DDI 8 context's pixel shaders reach the DX9
   table where the engine has `draw_shader9_vs`.
5. **The claim**, the Carrizo only.
6. **Measure** on the t630: V9XD32 all rows and the new mode, V9XD9 158
   and `/hwvs` unchanged, 3DMark 2001 SE with grabs against today's
   software-processing frames and V9XPROF. Scores recorded, not compared.
   Then a DX8 game beside 3DMark (decision 1).

## Decisions owed

1. **A DX8 game** to check beside 3DMark 2001 SE, since the claim
   changes every DX8 title on the Carrizo.
2. **Whether a draw the GPU path refuses** (a point list with scaling, a
   negative base vertex in a non-resident draw, a shape the engine
   declines) falls back to the CPU for DX8 as it does not for DX9 today
   (under the claim the runtime sends untransformed vertices, so the CPU
   path would have to transform them), or stays undrawn and counted.

## Risks

- The claim changes every DX8 title on the Carrizo at once. DX9's path
  needed five rounds to match the software path's frames (declarations,
  vs_2_0, undrawn draws, fixed-function stage colour, DX7 records); those
  fixes are shared, but DX8's own records may differ.
- 3DMark 2001 SE's lobby and Nature tests use vertex shaders with
  pixel shaders; a ps 1.x shader that the DX9 table translates
  differently from the older table's would show there first.
