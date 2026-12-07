# FX 5200: the Direct3D HAL on the Rankine engine, V9XD32 passing

Date: 2026-12-07
Machine: M-28DFMK, boots 34 to 36.
Plan: [docs/plans/nvidia-nv34-3d.md](../plans/nvidia-nv34-3d.md), Phase 4.
Evidence: [`hal/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/hal/) (boot 34),
[`hal2/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/hal2/) (boot 35),
[`hal3/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/hal3/) (boot 36), and
`3d/V9XN343D-p3-zmix.INI`, `-p3-a8r8g8b8.INI`.

## What was built

- **`eng_nv34.c`**:
  - Before the first 3D batch of each channel bring-up, it writes the 3D
    object (0697h), a class-3Dh DMA object and RAMHT slots 8 and 9. It
    then loads nouveau's default PGRAPH context image from instance
    13000h and sends the 2D opening again, which the load replaced: what
    V9XN343D did before its draws.
  - It exports 3D begin, submit and finish.
  - The idle test also requires PGRAPH_INTR to be 0, since a trap holds
    GET at PUT and STATUS at 0.
- **`d3d_nv34_map.c`** (host-tested) and **`d3d_nv34.c`**:
  - Each batch carries the whole state: the builder's init for the
    target, flat or smooth shading, depth, blend and alpha test.
  - A fragment program is built per draw from the keyed fixed-function
    builder. It is written into the second half of the engine's reserve,
    with the engine idle.
  - Vertices go through the fixed-function path at (sx, sy, sz) times w,
    with w (phase 3's w finding).
  - Each texture is placed with level 0 linear and a swizzled copy beside
    it. The CPU rebuilds the copy after an Unlock or a Blt.
  - Z buffers and offscreen targets are placed on 64-byte pitches.
- **Wiring:**
  - CAP_D3D and `hardware-nv34` on the row;
  - `V9X_D3D_SELECT_NV34` (23);
  - r3d engine id 19, with no hardware-texture branch, so OpenGL and
    Glide draws are refused and drawn by the render interface's CPU
    fallback.

## Three runs of V9XD32

V9XD32 sets 1024x768x32 itself and asks for a 16-bit Z buffer, so both of
its runs (from a 16 and from a 32 bpp desktop) drew at 32 bpp.

| Boot | Failures | What failed | Cause |
|---|---:|---|---|
| 34 | 27 | nearly every pixel check | X8R8G8B8 writes FFh in the top byte (phase 3 had seen it); V9XD32 requires 00. Depth draws refused: the map paired Z16 with R5G6B5 only |
| 35 | 3 | T3, T5, T8 (depth) | the builder held the Z16 pitch (1280) to the colour row (2560) and refused the init |
| 36 | 0 | - | - |

The changes between them, all in the builder and the map:

- A 32 bpp target is A8R8G8B8 with alpha masked out of the colour write,
  so the top byte keeps the 00 the clear left. With it, T1 went from 990
  bad pixels to none.
- Flat shading uses the engine's flat shade model, with the first vertex
  provoking.
- Z16 under a 32 bpp target. Mesa never draws this pair. Before relying
  on it, V9XN343D `/p3 /zmix` ran phase 3's depth regions at 32 bpp over
  Z16: they passed. The two texture regions that failed did so the same
  way without `/zmix`, because the probe's model expects the FFh top byte
  that the masked alpha no longer writes; that model is not updated.
- The depth pitch is checked against the depth row (width times the
  depth cell), not the colour row.

Boot 36, V9XD32 at both runs:
- `Failures=0`, `Result=PASS`;
- `RunIdleTimeouts=0`, `RunFifoTimeouts=0`;
- T3, T5 and T8 pass.

Skipped, because their capabilities are not published:
- T21 (no mip caps);
- T12 (one stage);
- T24 (no D24S8);
- T18 (no T&L);
- T19 (no pixel shaders).

V9XGDI `/accel /noinject` at 1024x768x16 after each V9XD32 run passed
(boots 34 to 36, `Poisoned=0`). So the 2D path and the GDI arm still draw
exactly after the 3D context load on the shared channel.

## Not done

- 32-bit Z: the Z24S8 cell keeps depth in its top 24 bits, the core's
  32-bit fill and format assume the low 24.
- Mip levels, DXT, colour keys, a second stage, stencil (writes still
  open), PS 1.x.
- OpenGL and Glide through the engine (explicit draws are refused).
- SIFM: a texture's copy is rebuilt by the CPU reading video memory over
  uncached PCI. That costs tens of milliseconds per texture; not timed.
- Games, and 3DMark 2000.
