# Pixel shader 3.0, slice 5c: vPos and vFace

Date: 2026-12-06. Machine: the i5-4570 with the R7 250 (Oland), Windows 98
SE, DirectX 9.0c. Plan: the PS 3.0 step of
[`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
slice 5c. Evidence: [`docs/probe/ps30-vpos-vface-oland-2026-12-06/`](../probe/ps30-vpos-vface-oland-2026-12-06/).
Before it: [`2026-12-06-ps30-flow-control.md`](2026-12-06-ps30-flow-control.md).

## What changed

- **vi_ps20 takes vPos and vFace** (the misc register file, 17). A
  program that reads them reports `info->position` and `info->face`,
  and its prologue copies them out of the SPI's inputs before anything
  writes v2 up:
  - vPos: POS_X_FLOAT and POS_Y_FLOAT less 0.5, into the VGPRs 1.x uses
    for its pad rows (3.0 has none). z and w read 0, the interpreter's
    choice.
  - vFace: FRONT_FACE compared with zero (`v_cmp_eq_u32`), then -1.0 or
    1.0 by `v_cndmask`, into v126. `V9X_VI_PS20_VGPRS` goes from 126 to
    127; the allocation, in fours, is still 128.
- **vi_3d's TL draw** gains `ps_position` and `ps_face` (appended, zero
  keeps the old stream). With either it writes SPI_PS_INPUT_ENA and
  _ADDR again: PERSP_CENTER plus POS_X/Y_FLOAT (300h) and FRONT_FACE
  (1000h). With the face also SPI_BARYC_CNTL FRONT_FACE_ALL_BITS and
  PA_SU_SC_MODE_CNTL FACE (clockwise front). Hardware culling stays off;
  the core culls.
- `d3d_vi.c` carries the two flags from the build through its PS 9 cache
  into the draw.

## Two hypotheses, both from reading, both survived

1. **The hardware's position is half a pixel past D3D9's.** POS_X_FLOAT
   is the pixel's centre in the rasteriser's frame, x + 0.5; D3D9's
   vPos is the whole number, its own centre (the PA is told D3D centres,
   PIX_CENTER clear). So the lowering subtracts 0.5. Had the hardware
   reported the whole number, every point would read about `FF8080`
   (red, half a pixel in x and y).
2. **FACE set makes a clockwise triangle the front one.** Direct3D's
   front face is clockwise as seen. The vertices reach the PA in screen
   space, y down. Had the bit meant the other winding, the two halves
   would swap colours. FRONT_FACE_ALL_BITS with a zero test is how RADV
   and ACO read the face; the sign-bit form was not tried.

Neither was taken from AMD documentation; the card is the evidence.

## Host

`test_vi_ps20.c`:
- The harness hands the model what the hypotheses say the hardware does:
  each pixel's centre + 0.5 in v2-v3, then FRONT_FACE all ones for quad 0
  and zero for quad 1. The interpreter gets whole-number positions and
  +1/-1.
- Programs: vPos read whole, scaled, its fraction and through cmp; vFace
  through cmp and a dynamic if; both with a texcoord input, the dcls out
  of order; fxc's ps_3_0 for the new row.
- 54 programs match the interpreter. These mutations are each caught:
  no 0.5 offset, the face's two values swapped, the face read from v2
  when vPos is also present.

`test_vi_3d.c` checks the last write of each register for neither, vPos,
both, and vFace alone (PERSP_CENTER 2, 302h, 1302h, 1002h; BARYC
1000000h and FACE 4 only with the face).

## Card

The caps still claim PS 2.0, so the row ran under a measurement HAL
claiming PS 3.0: this tree plus the SWVP measurement's caps, not in the
tree.

V9XD9's new `Sm3VposVface` row draws `sm3_vpos_vface_hlsl.fx` as fxc
compiles it, c0 = (64, 64), culling off, cleared to magenta. The left
half is two clockwise triangles, the right half two anticlockwise. The
pixel shader checks vPos against the pixel its interpolated position
names, then draws vFace's sign.

| Points | Expected | Got |
|---|---|---|
| (8,16) (24,16) (8,48) (24,48), clockwise | FF00FF00 | all FF00FF00 |
| (40,16) (56,16) (40,48) (56,48), anticlockwise | FF0000FF | all FF0000FF |

- No point is red, so vPos is within a quarter pixel of the expected
  pixel in both axes at all eight. Hypothesis 1 holds.
- The sign follows the winding the right way. Hypothesis 2 holds.
- `ps9-summary` rose from 48 to 52 triangles, none refused or dropped.
- Every other row passed under the claim, `Sm3Outputs` and `Sm3Flow`
  included.

## Not covered

- Whether vFace follows D3DRS_CULLMODE. This takes clockwise as front
  whatever the cull mode says. That is a recollection of how Wine
  handles it, not checked against Wine's source or any Microsoft
  document, and the row draws with culling off only.
- vPos in a multisampled target, and vPos.zw (undefined in D3D9).
- A render target other than the 64 x 64 back buffer.

## State left

The 4570 runs a HAL built from this tree with no measurement code: PS
2.0 claimed, hash matched. V9XD9 passes there, with the three SM3 rows
skipped.
