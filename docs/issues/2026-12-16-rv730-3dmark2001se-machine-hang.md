# HD 4670 (RV730): the command processor stalls when draws are queued

Filed 2026-12-16 as "the machine went silent 30 seconds into 3DMark 2001 SE".
Machine M-0Q9BFK, Radeon HD 4670 `1002:9490`, Windows 98 SE, DirectX 9.0c.

**Status 2026-12-17: worked around, cause unknown.** The driver now finishes
each submission on this card before it writes the next. 3DMark 2001 SE then
ran to the end twice, and every release probe passes. Evidence:
[rv730-hd4670-stall-2026-12-17](../probe/rv730-hd4670-stall-2026-12-17/).

## What happens

With several draws queued, the CP stops partway through 3DMark 2001 SE's first
game test. It did so in every run that queued them (eight of eight, counting
the last below). The driver then gives up on Direct3D, and what follows varies:
the benchmark finishing without 3D, a mode change that fails, or the machine
stopping or restarting.

On the first night the trail ends at `enable-start` with no `enable-ok`: the
mode change after the stall did not return.

What seven stall dumps (`V9XR6CP.TXT`) agree on:

- It comes late in a frame, most often in the benchmark's on-screen text, and at
  nearly the same point of the scene each time.
- The draws are ordinary. Their vertices are finite and on the screen.
- What is busy differs. Run 1: the pixel pipe, SX, DB and CB. Runs 2 and 3: the
  VGT alone, colour and depth clean. The rest: nothing but the CP.
- The packet it stopped in differs from run to run, counting back 48 dwords (the
  MEQ) from the read pointer.

## Runs

All on 2026-12-17 but the first. Each is one start of the benchmark at its
defaults, 1024x768x32. "Stall" is a new dump.

| Run | Boot | Change under test | Result |
|---|---|---|---|
| 1 | 11 | none (`d82f4875`) | stall, machine hung |
| 2 | 13 | Linux's golden registers and clock gating (`c36443e8`) | stall |
| 3 | 14 | none; the dump now has vertices | stall, machine restarted |
| 4 | 16 | **each submission drained before the next** | **finished, 1233** |
| 5 | 17 | `PS_PARTIAL_FLUSH` before the SQ split is rewritten | stall |
| 6 | 18 | last ring dword read back before the write pointer moves | stall |
| 7 | 19 | `FULL_CACHE_ENA` on whole-cache syncs | stall |
| 8 | 20 | ring at most half full, pauses between register polls | stall |
| 9 | 21 | drained every 16th submission | machine off the network 5 minutes, restarted; no dump |
| 10 | 23 | each submission drained, as committed | **finished, 1241** |

Run 9 is counted as a failure. Without a dump, that it was this stall is
assumed.

After run 10 `CP_ME_CNTL` read 0, the read and write pointers were equal and
`GRBM_STATUS` was idle. The driver halts the CP when it gives up and draws by no
other way, so the card drew the whole benchmark. **Nobody has seen the picture.**

## Ruled out

- **Missing start-up registers.** Golden lists and gating added: no change.
- **Register writes that never landed.** V9XRVMM now reads 44 of the chip's 3D
  set-up registers. After the driver's start they hold what Linux's
  `rv770_gpu_init` would leave.
- **Bad vertices, or one bad draw.**
- **The SQ split rewritten under a running draw**, **a ring too full**,
  **polling too hard**: runs 5 and 8.
- **A stale ring in video memory**, less firmly: run 6's read back goes through
  the same host path as the write, so it does not prove what the CP saw.
- **The frame grab** armed in run 1: later runs had none.
- **Load alone.** Runs 4 and 10 include the fill-rate and polygon tests.

`FULL_CACHE_ENA` did not cure it but is kept: Linux sets it from the RV770 on
for a sync of everything, and this driver did not.

## Left open

- The cause. What separates a run that works is that the CPU writes the ring and
  the vertices only while the card is idle. Not tried: several draws written
  while idle and started together, which would tell the CP reading ahead from
  the CPU writing underneath.
- The cost. CPU and card take turns. The score has no comparison on this card.
- The clocks, still unread.
- Whether the same happens on other R7xx cards. None is claimed.
- After a stall a mode change can hang the machine. The driver halts the CP and
  soft-resets its blocks, which is not enough.
