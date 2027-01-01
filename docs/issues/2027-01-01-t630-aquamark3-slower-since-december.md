# t630: AquaMark 3 is 5 % slower than on 26 December; half of it is two parts of PR 93 that this card has no use for

Date: 2027-01-01. HP t630 (Carrizo R7E), Windows 98 SE, boots 159 to 167, 1024x768x32, vertical sync
as installed. [Every run](../probe/hd4600-aquamark3-2027-01-01/runs-t630.txt).

Status: half of it fixed in 1.15 development, at the end; the other half is open.

## When

By the time chapters 2 to 9 take; the first is unsteady after a restart.

| Build | Time | Against 26 December |
|---|---:|---:|
| `603def68a`, the build that scored 12,445, run again tonight | 377.6 s | |
| `e97c11bcf`, that evening | 382.2 s | +1.2 % |
| `b448cd08f`, 29 December | 391.8 s | +3.7 % |
| `5d41fa418` and uncommitted work, 1 January | 400.4, 402.0 s | +6.0, +6.5 % |
| `3b4cc4477`, with the surface lookup | 396.2, 397.1 s | +4.9, +5.1 % |

One run each where one time stands. The old build still gives its old chapters, so it is the driver
and not the PC. `54872e348` of the 28th cannot be judged: it dropped the vertex shader draws
(`853dd5911` put them back).

## Where

V9XPROF on the first and the last build, over the same 5,207 frames, scaled to the runs without it:
425.8 and 443.2 s, 17.4 s more. One profile of each.

| | 26 December | Now |
|---|---:|---:|
| `v9x_d3d_dp2_dx8`, reading the program's commands | 1.1 s | 5.1 s |
| `d3d_ps.c`, writing pixel shaders for fixed-function stages | 7.8 s | 12.2 s |
| The rest of `d3d_core.c` | 42.2 s | 48.1 s |
| `d3d_vi.c` | 85.5 s | 89.7 s |
| Waiting for the GPU or the screen | 36.2 s | 33.9 s |

- **`v9x_d3d_dp2_dx8`**: `d9bd406ca` (PR 93) copies each vertex shader constant into
  `v9x_d3d_vs_state`, one float at a time. Its samples lie in that loop. It is for the HD 4600's vertex
  stage and the processor's; the Radeons take their constants from `d3d_vp.c`, which had them already.
- **`d3d_ps.c`**: `1df257c50` (PR 93) rewrote the shader writer for more combines. Each draw without a
  pixel shader writes its program again, and then looks it up among the ones it has.

The other half is spread thin, no function above 2 s. Some may be layout, as on the HD 4600
([record](2027-01-01-aquamark3-terrain-destroy-scans.md)).

## Ruled out

The wait for a pending flip before each draw (`75e43e19a`): the merge with it switched off by one
byte gives 11,788 and 11,723, against 11,779 and 11,717. This card's engine has had a wait of its own
since 2026-11-18.

## What to do

- Copy the constants a row at a time as they are.
- Keep the last few programs written, by the stages they were written for, so that a draw with the
  same stages writes nothing.

Every card that runs shaders has both. At most some 12 s of 443 here.

## The two parts fixed

- `v9x_vs11_set_constants` (`r3d_vs11.c`) copies the constants as the words they come in, whole runs at
  once.
- `v9x_d3d_ps_fixed_kept` (`d3d_ps.c`) keeps the last eight programs written for a context with the
  stages they were written for. A setup the writer cannot translate is kept as that.

One V9XHAL.DLL with one byte different, built for the measurement with both ways in it:

| | Off | On |
|---|---:|---:|
| t630, chapters 2 to 9 | 396.0, 397.3 s | 387.0 s |
| HD 4600, average, `VSync=2` | 28.82, 28.63 fps | 29.19, 29.00 fps |

2.4 % on the t630, one run with them on, and 1.3 % on the HD 4600. The HD 4600 reads the copied
constants; the t630 does not. The build committed gives 29.23 fps on the HD 4600. The two changes were
not measured apart.

The t630 is at 2.5 % over its time of 26 December, from 5.

V9XD9, `/hwvs` and V9XD32 answer every row as before on both (351 rows on the t630, all passing; 386
on the HD 4600 with the failures it had). `run-checks` passes. The host tests ask for 20,000 setups and
compare each kept answer with one written afresh.

The HD 4600 ran it on the merge of GitLab's main of 20:19: memory in front of DirectDraw's mapping
(`9cc08aca9`) and that mapping write-combined (`6ef290b8a`) work together there, 0.78 cycles a byte
through a DirectX 9 lock and 0.25 for a DirectX 8 upload.

No other card has run it, and no game.
