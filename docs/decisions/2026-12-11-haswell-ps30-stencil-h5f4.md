# Stencil on Haswell (H5f4): D24S8 as Z24X8 plus a W-tiled plane, two-sided included

Date: 2026-12-11. The 4570 (HD 4600), boot 467. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H5f4. Evidence:
[`docs/probe/haswell-ps30-h5f-2026-12-11/`](../probe/haswell-ps30-h5f-2026-12-11/)
(`*-run6-stencil.TXT`). Before:
[`2026-12-11-haswell-ps30-volumes-h5f5.md`](2026-12-11-haswell-ps30-volumes-h5f5.md).
The Oland's:
[`2026-12-07-ps30-caps-5f4-stencil.md`](2026-12-07-ps30-caps-5f4-stencil.md).

## The buffer

Gen7 keeps stencil in a buffer of its own (3DSTATE_STENCIL_BUFFER),
W-tiled, not in the depth cell. Gen3 does keep it in the cell. So a D24S8
here is a Z24X8 (D24_UNORM_X8, Y-tiled as before) with an 8-bit plane
after it in the same block:

- the plane's pitch is the width in whole 64 bytes, and its rows the
  height in whole 64 (a W tile is 64 × 64);
- it starts where the depth's Y-tile rows end, which is on 4 KB.

The command takes twice the pitch less one, with Haswell's enable at DW1
31. Mesa's Gen7 code says W tiles hold two rows interleaved, from the
BSpec. 3DSTATE_DEPTH_BUFFER DW1 27 enables stencil writes. These fields
are recalled from Mesa, not read in the PRM here; the card run tests
them.

## What changed

- **Builders** (`hsw_3d.c`):
  - `v9x_intel_hsw_depth_stencil_ops`: DEPTH_STENCIL_STATE DW0-1. Test,
    function and ops front and back, buffer write, double-sided, the
    four masks.
  - `v9x_intel_hsw_cc_stencil_ref`: COLOR_CALC_STATE DW0's references.
  - The draw batch emits the stencil buffer for a draw's
    `stencil_buffer`.
  - **Cull:** a clockwise cull is now CULLMODE_FRONT. Before, it made
    counter-clockwise the front face and culled the back. The hardware's
    front face is now clockwise for every draw, which two-sided stencil
    reads.
- **Map** (`d3d_hsw_map.c`, `v9x_d3d_hsw_stencil`):
  - Direct3D's functions are Gen's (ALWAYS 0). The ops are reordered:
    INVERT 7, INCR 5, DECR 6.
  - With two-sided on, the CCW states are the back face's.
- **Placement and draw** (`d3d_hsw.c`):
  - `create_depth` adds the plane's rows for a DDPF_STENCILBUFFER
    format.
  - A draw binds the plane whenever the depth is bound. Stencil with the
    depth off keeps the buffer, testing ALWAYS with no depth writes, as
    Gen3's and the Oland's do.
  - All three state writers (fixed function, PS 1.1, PS 2.0) write the
    stencil words and the reference.
- **Clears:**
  - `v9x_d3d_hsw_depth_fill` takes the masked fill's mask. A D24S8's
    stencil part is written by the same depth-only draw: stencil test
    ALWAYS, every op REPLACE, the value's top byte as the reference.
  - `eng_hsw.c` gains `fill_masked`, so a depth-only or stencil-only
    clear reaches it.
- **Caps:** Haswell's `stencil_bits` is 8, so D24S8 is published at every
  DDI level, and its limits gain `V9X_D3D_DX9_STENCIL` (TWOSIDED). Ivy
  Bridge and Sandy Bridge keep none.

## Host

- `test_intel_hsw_3d`:
  - the stencil words by hand, one-sided and two-sided;
  - the reference beside the alpha-test bit;
  - the stencil buffer command, with and without writes;
  - CW cull as CULLMODE_FRONT.
- `test_d3d_hsw_map`: functions, the op order, two-sided, the exchange
  for a counter-clockwise front, refusals.

## Card

Boot 467, the HAL of this tree, which claims BLEND through STENCIL with
PS 2.0 still the version claimed. The upload went through first time.

| Row | Read |
|---|---|
| Stencil9, ten ops under ALWAYS then EQUAL | green each: PASS |
| Stencil9 Negative, EQUAL 1 over 0 | blue: PASS |
| Stencil9 TwoSided, CW INCR / CCW DECR from 5 | EQUAL 6: left green, right blue; EQUAL 4: left blue, right green: PASS |
| Stencil9 StencilClear, a stencil-only clear to 7 over depth 0.3 | EQUAL 7 green, and the depth kept: PASS |
| Stencil9 ZClear, a depth-only clear | the stencil kept: PASS |
| Stencil9 Shader, EQUAL 7 under the c31 shader | green: PASS |
| V9XD32 T24 (DirectX 7, D24S8) | PASS; it read SKIPPED-NO-D24S8 before |

V9XD9 and V9XD32 are `Result=PASS`, every other row as before, T11's
culling among them. That is the first card evidence for CULLMODE_FRONT.
T24 also reads stencil bytes back through a lock; its verdict passed,
so those sub-checks do not decide it (not examined further).

## Not covered

- **A lock of a D24S8** sees the depth cell's X8 byte, not the stencil:
  the plane is apart and W-tiled. CPU stencil reads and writes are not
  served.
- **Ivy Bridge** shares the code but claims nothing (H6).
