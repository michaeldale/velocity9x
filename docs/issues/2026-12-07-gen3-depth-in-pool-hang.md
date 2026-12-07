# Gen3 depth buffer in the texture pool: nothing drawn, then fatal exception 0E

Opened 2026-12-07. Machine: the netbook (GMA 950, 945GSE, 8 MiB stolen,
10.0.1.6), Windows 98 SE, DirectX 9.0c, desktop 1024 × 576 at 16 bpp.
Evidence:
[`../probe/gen3-pool-depth-netbook-2026-12-07/`](../probe/gen3-pool-depth-netbook-2026-12-07/).
The code is not on main; it is in a `git stash` entry, "pool-depth wip"
(on main after 17f7eb0f).

## Why it was tried

3DMark03, with DXT and framebuffer alpha in place, stopped with "Display
open failed - Out of video memory"
([`../decisions/2026-12-07-gen3-framebuffer-alpha.md`](../decisions/2026-12-07-gen3-framebuffer-alpha.md)).

- At 1024 × 576, 32 bpp, a front buffer, a back buffer and a D24S8 depth
  buffer are about 6.75 MiB. The netbook has 8 MiB stolen.
- Only textures may use the DVMT pool
  ([`../plans/intel-gen3-system-memory-textures.md`](../plans/intel-gen3-system-memory-textures.md):
  render targets and depth were out of that plan's scope).

## What the stashed change does

- `v9x_d3d_i9xx_create_depth` tries stolen memory first, as before. Only
  when stolen memory has no room does it place the Z buffer in the pool
  (`v9x_d3d_place_block_pool`, new in `d3d_place.c`).
- The core's depth validation resolves the offset with
  `v9x_surface_sample_offset` and bounds it by the end of its own range.
  It logs `depth-in-pool` to V9XD7.LOG when it accepts one there.
- Gen3's `bind_depth` bounds by `v9x_d3d_i9xx_range_end`, which is
  host-tested.
- A new V9XD9 row, PoolZ9: a full-screen X8R8G8B8 device at the desktop's
  size with one back buffer and D24S8, drawing a depth-test pattern
  (front, behind, nearer).

## What was seen

1. **A diagnostics counter appended to `V9X_D3D_DIAGNOSTICS`, HAL swapped
   alone** (boot 400). DirectX 9 disabled the HAL: CapsHr 8876086A, no
   device (`V9XD9-shared-struct-mismatch.TXT`).
   - The 16-bit driver, not swapped, kept the old layout.
   - Removing the counter brought the HAL back. A field appended to that
     struct needs the whole driver set installed, not the HAL alone.
2. **Two back buffers** (FLIP): CreateDevice DDERR_OUTOFVIDEOMEMORY
   before any depth (`V9XD9-two-backs-out-of-memory.TXT`). With COPY it
   was D3DERR_INVALIDCALL, since COPY takes one back buffer.
3. **One back buffer plus D24S8** (boot 402):
   - CreateDevice succeeded. On the committed HAL (no pool fallback) the
     same device fails with DDERR_OUTOFVIDEOMEMORY (boot 404,
     `V9XD9-committed-hal-no-device.TXT`), so the depth buffer went to the
     pool.
   - Nothing was drawn: all three reads were the blue clear colour.
     Without depth the core would still have drawn the quads untested,
     so the draws themselves were refused or never reached the target.
   - V9XD9 wrote its whole report (`Result=FAIL`), then the netbook
     stopped answering, ICMP included.
   - Its screen showed "A fatal exception 0E has occurred at
     0028:C001AB04" (Michael's photograph). That is a ring-0 page fault
     in the VMM's own range, a different address from the November
     agent-reset faults at 018F:BFF86EBD
     ([`2026-11-14-netbook-fatal-exception-0e-at-agent-reset.md`](2026-11-14-netbook-fatal-exception-0e-at-agent-reset.md)).
   - A key press continued. The agent came back only after a restart.
   - V9XD7.LOG has no `depth-in-pool` line. It ends at a DDI 9
     handshake, so its tail is likely lost with the hang.

## Hypotheses, none tested

- **The draws were refused** by something that bounds the depth buffer
  by stolen memory. This is not found in the core, the Gen3 bind or the
  decoder on a reading of each.
- **The GPU stopped on depth writes into pool pages:**
  - the pool's PTE type for a render cache write;
  - or the depth clear: the CPU clear through the aperture, or the
    blitter, which resolves surfaces with the stolen-only
    `v9x_surface_offset`.
- **The 0E came from releasing the device or the pool block,** not from
  the draws.

## State

- The netbook runs the committed HAL again: 17f7eb0f, no pool depth,
  boot 404. V9XD9 there is `Result=PASS`, with PoolZ9
  `SKIP-NO-DEVICE`.
- Each further experiment here can blue-screen the netbook, which needs
  someone at its keyboard.

## 2026-12-07 (later): staged, the cause of "nothing drawn" found

V9XD9 gained `/poolz:N`, which runs PoolZ9's stage N alone. Each stage
uses the pool Z one more way. Run on the stashed code (boot 405):

| stage | what it does | result | netbook after 20 s |
|---|---|---|---|
| 1 | device made and released | `depth-in-pool 00800000 00001040 00000400 00000240` logged | up |
| 2 | and a target + Z clear | target blue, PASS | up |
| 3 | and a quad, Z test off | red, PASS | up |
| 4 | and a quad tested LESS, no writes | **blue: nothing drawn** | up |

Stage 4 reproduced the failure without a hang. V9XTRACE snapshots either
side of it (`counters-*-stage4.ini`) gave the cause:

- `Dp2Clear2Refused` rose by one: the driver refused the clear.
- `I9xxDepthDraws` rose by one: the draw did go to the GPU.
- The DirectX runtime then cleared the target itself, but the pool Z kept
  whatever that memory held, so every LESS test failed.

Why the clear was refused:

- A D24S8 clear goes only through `v9x_hal_depth_stencil_fill`, and a
  refused rectangle fails the whole clear. It never falls to the CPU
  clear, which writes whole cells.
- That fill's `v9x_fill_rect_valid` resolved the surface with the
  stolen-only `v9x_surface_offset` and bounded it by `fb.vram_bytes`.

The fix (`ddhal_core.c`): `v9x_fill_rect_valid` takes a Z buffer in the
pool, bounded by the pool's end. Colour fills are unchanged.

- Gen3's blitter builder still refuses a destination past stolen memory
  (`i9xx_blt.c`, `v9x_i9xx_blt_extent`). So a pool Z is filled by the CPU
  fill through the aperture, the path texture uploads to the pool already
  take.
- With the fix, on the card:
  - Stage 4 passes (red).
  - Stage 5, the whole row with depth writes, passes (red, red, green).
  - The full V9XD9 run, the sequence that blue-screened before, gives
    `Result=PASS` with PoolZ9 PASS.
  - V9XD32 `Result=PASS`.
  - The netbook stayed up after every run.
- The failing stage 4's report was overwritten by the rerun. Its numbers
  are the ones quoted above.

**The fatal exception 0E** did not happen again in seven pool-depth runs
and a 3DMark03 run. It came on the one run where the clear was refused
and the full row ran. That the refused clear led to it is likely, but not
shown.

**3DMark03** got past "Display open failed" (boot 406, the fill fix installed):

- Game Tests 1-3 drew, with the depth in the pool. The trace shows
  `ZPlaced=8`, `D3dDepthOffset=0x00800000`, and `depth-in-pool` repeated in
  V9XD7.LOG.
- Game Test 1's frame is mostly white sky and dark grey planes, which
  looks wrong (`3dmark03-gt1.png`).
- Game Test 3 drew at about 0.5 fps (frame 9 at 19.79 s,
  `3dmark03-gt3.png`).
- Then it stopped: "Could not create render target depth-stencil surface -
  Out of video memory" (`3dmark03-depth-stencil-out-of-memory.png`). No
  score.
- Not traced: which surface failed, and whether the pool was full or the
  surface was a shape `create_depth` does not place (it places only a
  power-of-two packed row).
