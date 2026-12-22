# The GCN CP reads, waits on and writes the display controller's registers

Date: 2026-12-22

Status: **measured on one machine.** The t630 (W9QI1ED7, GX-420GI,
Radeon R7E 1002:9874, DCE 11), boots 70 and 71, measurement branch
`gcn-cp-dce-probe` (`b9994d48`, then the HDP fix; local, never merged).
Evidence: [`../probe/gcn-cp-dce-probe-2026-12-22/`](../probe/gcn-cp-dce-probe-2026-12-22/).
Step 0 of [the GPU-side flip plan](../plans/ati-gcn-gpu-side-flips.md).

## Why

The plan moves the flip's address write and the wait for it from the CPU
to the CP. That needs the CP to reach display controller D1's registers,
which Linux never does from the CP on GCN, and which nothing here had
measured.

## The probe

Once a boot, when the CP starts, each part synchronous by the scratch
register (packets as amdgpu's gfx_v8_0: COPY_DATA register to memory
with write confirm; WAIT_REG_MEM, register, equal under a mask, poll
interval 20h; WRITE_DATA to a register, engine PFP, write confirm):

| Part | What the CP did | Boot 71 |
|---|---|---|
| P1 | copied `GRPH_PRIMARY_SURFACE_ADDRESS`, `GRPH_UPDATE`, `CRTC_STATUS` to memory | `0`, `0`, `00020002`: the CPU's reads |
| P2 | waited for `CRTC_STATUS` bit 0 (vertical blank) = 1, copied it; then = 0, copied it; three times | `00050029` (in the blank), `00050002` (out of it); waits for the blank about 31.4M TSC ticks, about 15.7 ms at 2 GHz (GetTickCount 15 ms), waits out of it about 1.78M ticks, 0.9 ms |
| P3 | wrote the address shown (`0`) back, copied it and `GRPH_UPDATE` | address `0`, update `4`: the pending bit set by the CP's write; the CPU read the same after |
| P4 | wrote it again, waited for `GRPH_UPDATE` bit 2 = 0, copied it | the wait about 31.1M ticks (15 ms), update `0`; the CPU read it clear after |

Every part's scratch value landed; nothing timed out, and the release
probes passed on both boots.

## A dead end on the way

Boot 70 read slots 3-7 as the poison after slots 0-2 had been read once,
though the timings and the CPU's own reads showed P2-P4 ran. The slots
share a cache line, and the CPU reads the window through HDP: its read
cache kept the line. Boot 71 wrote `HDP_MEM_FLUSH` and `HDP_DEBUG0`
before each read of the slots, as `v9x_vi_cp_drain` does, and every slot
read what the CP wrote. Any CPU read of memory the CP writes outside the
drain needs the same.

## What this settles and what it does not

- The CP on the Carrizo reads, polls and writes D1's registers, and a CP
  wait on `GRPH_UPDATE`'s pending bit ends when the controller takes
  the address at the next blank. Decision 1 of the plan (a CP that
  cannot reach them) does not arise here.
- The probe wrote only the address already shown. Writing a new one,
  the high half (`GRPH_PRIMARY_SURFACE_ADDRESS_HIGH`, F4h here) and
  `GRPH_FLIP_CONTROL` from the CP, and a wait in the middle of a frame's
  draws, are step 1's to measure.
- What a CP wait costs in a running frame is not measured: the Oland's
  GPU-side waits between the CP and DMA engine cost 3DMark 2001 SE more
  than half its score ([record](2026-11-18-gcn-batch-cost.md)).
- Other DCE generations (Mullins' DCE 8, the Oland's DCE 6, the
  Cezanne's DCN 2.1) are not measured.
