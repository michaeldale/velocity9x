# GCN: flips written and waited for by the command processor

Status: proposed 2026-12-22. Step 0 done the same day: the CP reads,
waits on and writes D1's registers on the Carrizo, and its wait on the
pending bit ends at the blank
([record](../decisions/2026-12-22-gcn-cp-reaches-display-registers.md)).
Next: step 1. Follows step 5
of [ati-gcn-resident-vertex-buffers.md](ati-gcn-resident-vertex-buffers.md).

## Why

After the resident buffers, the largest cost in 3DMark03 on the t630 is
the CPU waiting for a flip: `v9x_eg_scanout_live` 16.3 % of samples,
`v9x_eg_flip_pending` 2.9 % and `v9x_vi_cp_fence_dword` 4.2 %
([record](../decisions/2026-12-22-gcn-resident-vb-drawn-in-place.md)).
The driver's counters say which wait: of 11,332 flips, 11,301 had the
frame's clear wait for the last flip (`BltFlipWaited`,
`v9x_blt_flip_guard`), and no draw waited.

Flips on GCN are queued (eg_scanout.c): Flip notes the frame's fences and
returns, and the CPU writes the display address once the frame is done.
The clear that starts the next frame lands in the buffer being taken off
the screen, so it waits on the CPU until the GPU has finished the last
frame and the controller has taken the address at the vertical blank.
While it waits the CPU builds nothing, so the frame costs the CPU's work
plus the GPU's plus the wait for the blank, instead of the larger of
them.

Polling fewer registers would not shorten that wait. Not waiting on the
CPU would: the CP writes the address after the frame's last draw has
finished, and the clear (and any draw into the retiring buffer) waits on
the GPU for the controller to take it. The CPU builds the next frame
meanwhile. The GPU still waits for the blank; vsync stays on.

## What is known and what is not

- The CP on GFX8 writes and polls registers outside the graphics block:
  amdgpu's `gfx_v8_0_ring_emit_wreg` (WRITE_DATA, DST_SEL register) and
  `gfx_v8_0_ring_emit_reg_wait` (WAIT_REG_MEM, MEM_SPACE register) are
  used on GMC and HDP registers. Whether the display controller's
  registers (DCE 11, D1's `GRPH_*` and `CRTC_*` at 6800h-6E8Ch) answer
  the CP was **not measured**. Linux does not flip from the CP on GCN.
- GPU-side waits have cost us before: on the Oland, the DMA engine
  polling the CP's fence and the CP waiting on the DMA fence took 3DMark
  2001 SE from 3670 to 1464, and an equal compare on a fence value hung
  the CP ([record](../decisions/2026-11-18-gcn-batch-cost.md)). The cost
  was never explained. So a wait here compares a masked bit for a fixed
  value, never a moving fence for equality, and its cost is measured
  before it is kept.
- Clears already run on the CP (`v9x_d3d_vi_color_fill`,
  `v9x_d3d_vi_depth_fill`), so the wait they need is a CP wait; nothing
  of SDMA's is needed except for clears the CP refuses.

## Steps

0. **Probe** (measurement branch, the t630, nothing kept). After the CP
   starts, the HAL runs once, each part only if the one before passed,
   and logs to `C:\V9XDIAG\V9XCPDC.LOG`:
   - **P1 read:** COPY_DATA (source a register, destination memory)
     of D1's `GRPH_PRIMARY_SURFACE_ADDRESS`, `GRPH_UPDATE` and
     `CRTC_STATUS` into the CP window, fenced; compared with the CPU's
     reads of the same registers.
   - **P2 wait:** WAIT_REG_MEM on `CRTC_STATUS` bit 0 (vertical blank)
     equal to 1, then the same for 0, each followed by a COPY_DATA of the
     register and the fence; the time from submission to fence on the
     CPU's clock, expected under one refresh.
   - **P3 write, no change:** WRITE_DATA of the address the controller
     already shows into `GRPH_PRIMARY_SURFACE_ADDRESS`, write-confirmed,
     COPY_DATA of it back; the CPU reads it and `GRPH_UPDATE`'s pending
     bit before and after.
   - **P4 a real flip from the CP** (only if P1-P3 pass): the desktop's
     own address written as P3, then the pending bit polled on the GPU
     (WAIT_REG_MEM `GRPH_UPDATE` bit 2 equal to 0) and the fence: the
     flip taken, by the GPU's account and by the CPU's read after.

   A CP that times out is given up as ever (the HAL drops to no 3D for
   the boot); the machine is `reset` after the probe either way.
   Recorded in `docs/decisions/` whatever it shows.
1. **The flip from the CP.** Flip appends to the open group: an
   end-of-pipe event for the frame, a CP wait for it, the address
   written (D1, and the clones Evergreen moves), a fence. Flip status
   reads the pending bit and that fence; the CPU no longer writes the
   address on GCN.
2. **The waits on the GPU.** A CP clear, fill or draw into the
   retiring buffer begins with WAIT_REG_MEM on `GRPH_UPDATE`'s pending
   bit, instead of `v9x_blt_flip_guard` and `v9x_d3d_vi_flip_guard`
   waiting on the CPU. A Lock of that buffer, and DMA-engine work into
   it, still wait on the CPU.
3. **Measure.** The same 3DMark03 run with V9XPROF and grabs (frames
   whole, nothing drawn into the shown buffer: `DrawsIntoPresented`,
   an OBS capture if the grabs cannot tell), V9XD32 and V9XD9 rows, and
   dispbench's flip safety. Then 3DMark 2001 SE, the record the Oland
   lesson came from. Scores recorded, not compared.

## Decisions owed

1. Whether a CP that cannot reach the display registers (P1 failing)
   ends this plan, or whether the wait moves to SDMA (POLL_REG_MEM on
   the register) or stays on the CPU.

## Risks

- A CP write to the controller at the wrong moment shows a torn or
  wrong frame for one refresh; a wrong register could blank the display
  until a mode set. P3 writes the value already there before P4 writes
  anything new.
- A CP wait that never ends stalls all 3D until the HAL gives the CP
  up. Every wait polls a bit for a fixed value with a poll interval, as
  amdgpu's do.
