# PS 3.0 caps, slice 5f4: stencil on the GCN engine, two-sided included

Date: 2026-12-07. Machine: the i5-4570 with the R7 250 (Oland), Windows 98
SE, DirectX 9.0c. Plan: [`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
5f4; the core's stencil work is [`stencil-buffers.md`](../plans/stencil-buffers.md)'s
(Gen3, then the NV50). Before it: [`2026-12-07-ps30-caps-5f3b-sizes.md`](2026-12-07-ps30-caps-5f3b-sizes.md).
Evidence: [`docs/probe/stencil9-oland-2026-12-07/`](../probe/stencil9-oland-2026-12-07/).

## What changed

- **The Oland's limits.** `stencil_bits` is now 8. Through the core's
  existing path this publishes D24S8 among the Z formats, at DDI 7 and
  DDI 8 too, and dwStencilCaps with all eight ops. A new
  `V9X_D3D_DX9_STENCIL` bit adds D3DSTENCILCAPS_TWOSIDED at DDI 9, so
  StencilCaps reads 1FFh.
- **Placement** (`d3d_vi.c`). The DB keeps stencil in a plane of its
  own, not in the cell's top byte as Gen3 does. A D24S8 is placed as
  its Z24 1D tiles, then, on 256 bytes, an 8-bit plane of the same
  pitch in pixels and rows: one block. `V9X_D3D_VI_STENCIL_OFFSET`
  says where the plane starts, for the placement and the map alike.
- **The DB** (`vi_3d.c`, Mesa's sid.h):
  - DB_STENCIL_INFO is STENCIL_8 in the depth's tile index, and the
    stencil read and write bases name the plane. They were invalid and
    named the depth before.
  - DB_DEPTH_CONTROL gains STENCIL_ENABLE, BACKFACE_ENABLE and the two
    functions.
  - DB_STENCIL_CONTROL takes the front ops and, when two-sided, the
    back ones.
  - DB_STENCILREFMASK and _BF hold the reference, the masks and
    STENCILOPVAL 1.
  - Two-sided sets PA_SU_SC_MODE_CNTL's FACE: clockwise is the front,
    as for vFace.
- **The map.**
  - Direct3D's functions less one.
  - The ops map as KEEP, ZERO, REPLACE_TEST, ADD/SUB_CLAMP for
    INCRSAT/DECRSAT, INVERT, and ADD/SUB_WRAP for INCR/DECR.
  - The back face comes from D3DRS_CCW_STENCIL* when
    D3DRS_TWOSIDEDSTENCILMODE is on.
  - Stencil on with depth off keeps the buffer bound, compare ALWAYS
    with no depth writes, as Gen3's does.
  - Only a 32-bit cell takes stencil.
- **The core.** D3DRS 185-189 are kept in the context (defaults off,
  ALWAYS, KEEP) and carried in `V9X_R3D_STENCIL`'s new `two_sided` and
  `ccw_` fields. They are zeroed with the rest when the surface has no
  stencil.
- **Clears.** `v9x_d3d_vi_depth_fill` takes the dispatcher's mask:
  - The stencil is written by REPLACE of the value's top byte under
    ALWAYS, depth writes on or off as the mask says.
  - The GCN 2D engine gains `fill_masked`, which the core's D24S8
    clears already call (`v9x_hal_depth_stencil_fill`).
  - A whole-surface D24S8 fill the CP declines does not go to the SDMA
    fill, which would miss the plane.

`v9x_d3d_vi_depth_fill`, already exported, gained a parameter. No new
exported function. Appended fields only.

## Host

- `test_d3d_state`: the CCW states route, and are zeroed without
  stencil.
- `test_d3d_vi_map`:
  - the plane's offset (640 × 480 Z24: 1228800 bytes in);
  - every op, the function, and the low bytes of reference and masks;
  - two-sided;
  - depth off with stencil on;
  - refusals: an op or function out of range, and stencil on a Z16.
- `test_vi_3d` (GFX6, the Oland's tile index 4): DB_STENCIL_INFO and
  the bases, DB_DEPTH_CONTROL, DB_STENCIL_CONTROL and the masks, one-
  and two-sided, and FACE only when two-sided.
- A mutation that mapped INCRSAT as a wrapping add was caught.

## Card

The clean HAL from this tree, at PS 2.0.

**V9XD9's new Stencil9 row.** A 64 × 64 D24S8, cleared to depth 1 and
stencil 0, drawn in fixed function. Every check passed:

| Check | What it does | Result |
|---|---|---|
| Ops | Each op over the target under ALWAYS, then an EQUAL draw of the expected value: REPLACE 5, INCRSAT 6, INVERT F9, DECR F8, INCR F9, ZERO 0, DECR wrapping to FF, INCRSAT holding FF, INCR wrapping to 0, DECRSAT holding 0 | all green |
| Negative | EQUAL 1 over 0 | blue |
| TwoSided | From 5, a clockwise quad on the left (front INCR) and a counter-clockwise one on the right (back DECR): EQUAL 6 and EQUAL 4 | left only, right only |
| StencilClearKeepsDepth | Depth 0.3 drawn red, a stencil-only clear to 7, a green quad at 0.5 under LESS | stays red |
| StencilClear | Then EQUAL 7 | green |
| ZClear | A depth-only clear, then EQUAL 7 | still green |
| Shader | EQUAL 7 under the ps_2_0 c31 shader | green |

Blend9, Bias9, Sampler9, Size9 and Depth still pass, and V9XD9 is
`Result=PASS`.

**V9XD32's T24.** This is the Direct3D 7 stencil test written for Gen3
(REPLACE mask then EQUAL, a Z-only clear keeping stencil, INCR on Z
fail, the write mask). It skipped on the Oland before, with no D24S8;
it now runs, and all four parts pass. V9XD32 is `Result=PASS`.

**The first run faulted in V9XD9 itself.** `d9_read` built
`<key>BackBufferFormat` in a 32-byte buffer. The 30-letter key
`Stencil9StencilClearKeepsDepth` overran it, and the faulting address
dereferenced the overwritten surface pointer. The key text is in the
stack dump of `V9XD9-probe-key-overrun.TXT`'s run. The 5f3 keys had
overrun it by a few bytes too, and survived. The buffer is now 80
bytes. That run's fault dialog held V9XD9.EXE open, so the next upload
failed until a reset.

## Not covered

- **CPU locks of a D24S8.** Lock converts the Z24 only; the stencil
  plane is not interleaved into the locked cells. T24 reads the cells
  (CellA FFFFFF, CellB 800000, depth alone), and Direct3D 9 does not
  let a D24S8 be locked.
- **Stencil with HiS or compression.** Both are off, as for depth.
- **DirectX 8 titles** on the Oland now get D24S8 and stencil where
  they ask. No game was run: neither 3DMark 2001 SE nor a stencil-shadow
  title.
