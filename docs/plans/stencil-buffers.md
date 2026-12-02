# Stencil buffers: Direct3D and OpenGL, Gen3 first

Status: done on Gen3. Started 2026-11-29; steps 1-10 passed on the
netbook by 2026-11-29, merged to main 2026-11-30 (`8c18dbb2`). Step 11
in part: the Tux Racer 1.1 demo takes pixel format 3 and races with
every draw on the engine (boot 383), but draws no shadow volumes, so
the game shows no stencil use; a Direct3D stencil-shadow game is not
chosen. Other engines are under Later.

## Why

No engine offers a stencil buffer: no `StencilCaps`, no Z format with
stencil bits, and the OpenGL ICD's pixel formats have none
(`glStencilFunc`, `glStencilOp` and `glStencilMask` are stubs). Two
consequences seen in the field:

- Tux Racer 1.1 asks for a stencil buffer (and, it appears, an
  accumulation buffer). On Avon's 9500 GT (M-KCC008, 2026-11-29)
  `ChoosePixelFormat` then picked one of Windows' generic software formats
  rather than the ICD's, and the game either failed to create its context
  (full screen) or said it found no accelerated card (windowed). A probe
  on the same machine showed any request for even one stencil or
  accumulation bit picks a generic format; colour, depth or alpha alone
  pick the ICD's (`docs/issues/` record to follow with the first gate).
- Direct3D 7/8 games with stencil shadows draw without them.

Gen3 (GMA 900/950) goes first: the netbook is at hand, its depth is already
D24X8 in a 32-bit cell, and its stencil is a field of state it already
emits (S5). Other engines follow the same split once Gen3 is measured.

## Sources

Gen3 fields from Mesa 20.3.5, both its classic and gallium i915 drivers
(personal intel driver research, `gen3-source-references`):

- S5 (`intel_reg.h` and gallium `i915_reg.h`): STENCIL_REF 23:16,
  TEST_FUNC 15:13, FAIL 12:10, PASS_Z_FAIL 9:7, PASS_Z_PASS 6:4,
  WRITE_ENABLE bit 3, TEST_ENABLE bit 2.
- STENCILOP (`intel_context.h`): KEEP 0, ZERO 1, REPLACE 2, INCRSAT 3,
  DECRSAT 4, INCR 5, DECR 6, INVERT 7. Gallium's
  `i915_translate_stencil_op` maps the saturating API ops to INCRSAT and
  DECRSAT and the wrapping ones to INCR and DECR.
- `_3DSTATE_MODES_4` (`i915_reg.h`): `CMD_3D | (0x0d << 24)`; `i830_reg.h`'s
  `0x16` is Gen2's and Gen3's `COORD_SET_BINDINGS`. Test mask
  15:8 enabled by bit 17, write mask 7:0 enabled by bit 16.
- `_3DSTATE_BACKFACE_STENCIL_OPS` (`i915_reg.h`): `CMD_3D | (0x8 << 24)`;
  emitted with two-sided stencil off.
- The compare encoding is the depth test's, already mapped and
  host-tested in `src/common/i9xx_depth.c`.
- The D24S8 depth format is the D24X8 one
  (`V9X_I9XX_DEPTH_FRMT_24_FIXED_8_OTHER`); stencil is the top byte.

## Decisions

1. **Stencil-ness comes from the format, not the cell.** D24X8 and D24S8
   are both 32-bit cells. Direct3D's D24S8 is a Z surface whose pixel
   format has `DDPF_STENCILBUFFER`; OpenGL's is a new pixel format 3.
   D24X8 contexts and formats 1 and 2 behave exactly as before.
2. **Depth fills keep stencil.** Every depth fill today writes the whole
   32-bit cell, which would zero stencil. On a stencil surface a Z-only
   fill writes the depth bits alone (the Gen3 blitter's RGB-only write,
   bit 20; alpha-only, bit 21, is the stencil-only clear) and the CPU path
   does the same by masked write. A stencil-less surface keeps the
   full-cell fill.
3. **One render-interface ABI bump.** `V9X_R3D_ABI_STATE`,
   `V9X_R3D_ABI_CLEAR` and `V9X_R3D_ABI_DESCRIBE` grow stencil fields
   together, version 8 to 9; V9XHAL.DLL and V9XGL.DLL are rebuilt and
   shipped together, as every ABI change is.
4. **Accumulation is a separate question.** If Tux Racer still lands on a
   generic format with stencil offered, the probe in step 10 says what it
   asks for before any accumulation work is started.

## Steps

Each step names its gate. Host tests are written failing first.

1. **Stencil op mapping.** `v9x_i9xx_stencil_op` in `i9xx_depth.c`:
   D3DSTENCILOP 1-8 to STENCILOP, unknown refused. Gate:
   `test_i9xx_depth.c`.
2. **Gen3 state words.** S5 stencil bits OR'd in after the retarget,
   `_3DSTATE_MODES_4` (both masks) and `_3DSTATE_BACKFACE_STENCIL_OPS`
   (two-sided off) at the head of a stencil batch only, the decoder
   taught both. A batch without stencil leaves S5's enables clear, so
   the masks it does not send cannot matter. Gate: `test_i9xx_3d.c`.
   Done 2026-11-29: `v9x_i9xx_stencil_bits`, `v9x_i9xx_stencil_state`,
   `v9x_i9xx_emit_stencil_masks`, limits `stencil_s5` and
   `stencil_modes4`; nothing emits them until step 7.
3. **Channel-masked depth fills.** RGB-only and alpha-only blitter fills
   at 32 bpp, and `v9x_cpu_fill_masked`. Gate: `test_i9xx_blt.c`.
   Done 2026-11-29: `v9x_i9xx_build_masked_fill_blt` and the decoder's
   two masked forms (flat builds only), `v9x_blt_fill_masked32` in
   `src/common/blt_mask.c` (`test_blt_mask.c`), and the HAL's
   `v9x_cpu_fill_masked`. Sourced by use: Mesa's classic i915
   `intel_blit.c` clears depth with RGB alone and stencil with alpha
   alone. Unmeasured on silicon; step 6 is the first caller.
4. **Direct3D formats and caps.** `stencil_bits` in the engine limits
   (Gen3 8), `DDPF_STENCILBUFFER` and D24S8 in the Z pixel formats and the
   DDI 8 list, `dwStencilCaps` where the engine has stencil, the context's
   stencil bits taken from its Z surface. Gate: `test_d3d_caps8.c`, then
   V9XD32's caps and Z formats on the netbook, which also shows how the
   DirectX 8 runtime describes D24S8 to CreateSurface (unmeasured).
   Host half done 2026-11-29: limits `stencil_bits` (Gen3 8), D24S8 as
   the third GUID_ZPixelFormats entry (stencil depth 8 in the R slot,
   mask FF000000h in B) and in the DDI 8 list, dwStencilCaps all eight
   ops, `v9x_d3d_depth_cell_bytes` taking a DDPF_STENCILBUFFER surface
   only on an engine with that stencil and the context's
   `stencil_bits`. The netbook half goes with step 7's boot; if DX8
   describes D24S8 without dwStencilBitDepth, the cell check is where
   it would be refused.
5. **Direct3D render states 52-59.** Tracked, defaulted (off, ALWAYS,
   KEEP, masks FFh), carried to the draw, zeroed with no stencil. Gate:
   `test_d3d_state.c`. Done 2026-11-29: `V9X_R3D_DRAW.stencil`, the
   context's eight states (defaults off, ALWAYS, 0, KEEP, masks
   FFFFFFFFh as d3dtypes.h has them), set through
   `v9x_d3d_apply_state` for DX5 and DP2 alike, and
   `v9x_d3d_state_fill` zeroing the whole stencil when the bound surface
   has none. The render interface's draws are zeroed and stay off until
   step 8.
6. **Direct3D clears.** Clear2 and DP2's clear write stencil through the
   step 3 fills; DDBLT_DEPTHFILL on a stencil surface writes depth only.
   Gate: V9XD32 T24 part (b). Code done 2026-11-29, gate with step 7:
   the DEPTHFILL body takes which parts to write, a stencil surface's
   DEPTHFILL writes depth only, Clear2 (and DP2's clear, which calls it)
   fills a D24S8 surface through `v9x_hal_depth_stencil_fill` and never
   the whole-cell CPU clear, and the engine ops gain an optional
   `fill_masked` (Gen3's narrows the blitter's channels; null elsewhere,
   where `v9x_cpu_fill_masked` serves).
7. **Gen3 draws.** The depth buffer bound when stencil is on even with
   depth off (compare ALWAYS, writes off); the builders' S5 post-pass.
   Gate: new V9XD32 T24 on the netbook at 16 and 32 bpp: (a) a REPLACE
   mask then an EQUAL draw lands only inside it; (b) a Z-only clear keeps
   the stencil; (c) INCR on Z fail; (d) the write mask.
   PASSED 2026-11-29 on the netbook, boot 381, at 32 and 16 bpp, with
   steps 4 and 6 (`docs/decisions/2026-11-29-gen3-stencil-on-the-netbook.md`).
   Which fill served the clears, blitter or CPU, is not counted yet.
8. **Render-interface ABI 9.** State, clear and describe gain their
   stencil fields; validation, describe and clear in the HAL follow.
   Done 2026-11-29 (host tests): the front ends write the new fields
   zero, OpenGL until step 9.
   Gate: `test_r3d_validate.c`, `test_r3d_clear.c`.
9. **OpenGL state.** `glStencilFunc`, `glStencilOp`, `glStencilMask`,
   `glClearStencil` and the clear's STENCIL_BUFFER_BIT, the queries, the
   attribute stack, display lists. Gate: the GL host tests. Done
   2026-11-29: GL 1.1's INCR and DECR clamp, so they go as INCRSAT and
   DECRSAT; nothing reaches the engine until a pixel format sets
   `stencil_bits`.
10. **OpenGL pixel format 3, D24S8.** Offered only where the engine has
    stencil. Gate: V9XGLP lists it, ChoosePixelFormat with a stencil
    request picks it (and with stencil plus accumulation, whichever it
    picks is recorded), and a stencil scene draws exactly. PASSED
    2026-11-29 on the netbook, boot 383: stencil picks format 3;
    stencil with accumulation picks a generic format (decision 4's
    question is answered: Tux Racer 1.1 needs accumulation too). Needed
    a DirectDraw 4 Z surface and colour-masked draws on Gen3
    (`docs/decisions/2026-11-29-gen3-stencil-on-the-netbook.md`).
11. **Games.** Tux Racer 1.1 on the netbook: `DrvSetPixelFormat index=3`
    in V9XGL.LOG and the game accelerated; then a Direct3D 7 or 8 game
    with stencil shadows, not chosen yet.

## Later

Other engines (limits plus their builders' stencil state; Haswell and
Gen4 already emit zeroed stencil state), the CPU rasteriser, two-sided
stencil, accumulation buffers, a 3D stencil clear.

The NV50 followed on 2026-12-01: D24X8, D24S8 and the stencil test on the
9500 GT, T24 and V9XGLP's stencil scene passing, Tux Racer 1.1 starting
on format 3 (`docs/decisions/2026-12-01-g96-stencil-tux-racer.md`). The
GT218 is unmeasured.
