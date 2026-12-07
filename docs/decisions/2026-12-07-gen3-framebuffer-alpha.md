# Framebuffer alpha on Gen3; 3DMark03 now stops at video memory

Date: 2026-12-07. Machine: the netbook (GMA 950, 8 MiB stolen,
10.0.1.6), Windows 98 SE, DirectX 9.0c, desktop 1024 × 576 at 16 bpp,
boots 398 and 399. Follows
[`2026-12-07-gen3-dxt.md`](2026-12-07-gen3-dxt.md). Evidence:
[`docs/probe/gen3-alpha-netbook-2026-12-07/`](../probe/gen3-alpha-netbook-2026-12-07/).

## Why

After DXT, 3DMark03's one warning was "Hardware does not support
framebuffer alpha", and every test stayed "Not Supported". No engine
offered A8R8G8B8 as a render target: DDI 8/9's format list
(`v9x_d3d_caps8_formats`) gave X8R8G8B8 alone.

## What changed

- **The format.** An engine with the new `limits.alpha_targets` (Gen3
  only) adds A8R8G8B8 to the list with
  D3DFORMAT_OP_SAME_FORMAT_UP_TO_ALPHA_RENDERTARGET (100h).
  - The value is the DirectX 8 DDK's `ddrawint.h`, from memory; the DDK
    on this machine predates it.
  - The runtime took an A8R8G8B8 back buffer once it was published. That
    is the only confirmation of the value.
- **The clear.** The core's Direct3D clear wrote `& 00FFFFFFh` into
  every 32-bit target.
  - It now writes the colour's alpha where the target is an A8R8G8B8
    surface on such an engine (`v9x_d3d_target_alpha`).
  - The CPU clear (`r3d_clear.c`) gained `V9X_R3D_CLEAR.alpha` for the
    same.
- **Gen3's alpha writes.** Gen3 already drew 32-bit targets as
  COLR_BUF_ARGB8888, but its retarget set S5's alpha write-disable on
  every one. That suits X8R8G8B8, whose top byte is not Direct3D's.
  - `v9x_i9xx_retarget_state_alpha` leaves the writes on for an A8R8G8B8
    target.
  - The decoder licenses that only with the new
    `v9x_i9xx_decode_limits.target_alpha`, and refuses the write-disabled
    block there.
- **Destination-alpha blending.** DESTALPHA and INVDESTALPHA are now
  published on Gen3 and drawn as BLENDFACT_DST_ALPHA (7) and
  INV_DST_ALPHA (8), Mesa gallium `i915_reg.h`'s codes.
  - On a target without alpha (565 or X8R8G8B8) they become ONE and ZERO
    (`v9x_i9xx_blend_factor_for_target`). Mesa's i915 rewrites them the
    same way, and Direct3D defines the destination alpha of such a
    target as one.
  - A pair that becomes ONE/ZERO is drawn opaque.
- **New exports:** `v9x_i9xx_blend_factor_for_target` and
  `v9x_i9xx_retarget_state_alpha` (`i9xx_3d.c`, 32-bit side only).
- **New V9XD9 row, Alpha9.** It makes a full-screen device at the
  desktop's size with an A8R8G8B8 back buffer, after the windowed one is
  released, and reads the alpha byte raw:
  - Clear to 40FF0000h: alpha 40h.
  - An unblended quad of diffuse 80FFFFFFh: alpha 80h.
  - A green quad blended DESTALPHA / INVDESTALPHA over that clear: RGB
    (BFh, 40h, 0).
  - It skips where CreateDevice refuses the back buffer.

Host tests (test_d3d_caps8, test_r3d_clear, test_i9xx_3d) failed against
stubs first:

- A8R8G8B8's ops with and without RENDERS_32.
- The clear's alpha byte, and its mask.
- DST_ALPHA's licence and its rewrite to ONE/ZERO.
- The retarget's S5 with keep-alpha, and keep-alpha refused for 565.
- The decoder's S5 with and without target_alpha.

Three existing checks changed with them:

- Factors 7 and 8 were asserted unlicensed; they are licensed now.
- A runtime-state refusal used 7 as its excluded code; it uses 11.
- The test limits helper zeroes the new field.

## Card

- **Formats and clear only (boot 398).** On the first HAL, which
  published the format and fixed the clear but left S5's write-disable:
  - Alpha9Clear passed (40h).
  - Alpha9Blend passed: the blend reads the alpha the clear wrote.
  - Alpha9Draw failed: the quad left 40h, and so did the blend
    (`V9XD9-alpha-writes-disabled.TXT`).
- **With the alpha writes kept (boot 399):**
  - Alpha9 passes. The draw writes 80h; the blend gives 70BF4000h, alpha
    70h being ¼ × FFh + ¾ × 40h.
  - V9XD9 `Result=PASS`.
  - V9XD32 `Result=PASS`: no regression on the X8R8G8B8 and 565 paths.
- **3DMark03** no longer warns. It lists Game Tests 1-4 "Selected", CPU
  tests 2 of 2 and feature tests 5 of 5 (`3dmark03-tests-selected.png`).
  - So framebuffer alpha was the blocker that the DXT step inferred.
  - Run, it stops at "Display open failed - Out of video memory" at
    1024 × 576, 32-bit (`3dmark03-out-of-video-memory.png`).

## The next blocker: 8 MiB of stolen memory

A full-screen 1024 × 576 device at 32 bpp needs three 2.25 MiB surfaces
with D24S8 depth: front, back and depth, 6.75 MiB. That is before the
ring, the GTT's share and whatever else is placed. The netbook has 8 MiB
stolen, and only textures go to the DVMT pool
([`../plans/intel-gen3-system-memory-textures.md`](../plans/intel-gen3-system-memory-textures.md)).

- 3DMark03's free version cannot change its resolution or depth.
- So it runs on this netbook only if render targets or depth can live
  in the pool, or the desktop is made smaller. The desktop route is
  unmeasured: whether 3DMark03 then picks a smaller mode was not tried.

## Not covered

- **Which allocation failed.** Not traced; the arithmetic above is the
  argument.
- **An A8R8G8B8 offscreen render target or texture render target.**
  OFFSCREEN_RENDERTARGET is still not published.
- **DESTALPHA on 565 and X8R8G8B8 on the card.** The rewrite is host-tested,
  but no probe row draws it there.
