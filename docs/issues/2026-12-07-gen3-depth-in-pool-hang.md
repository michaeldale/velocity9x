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
