# HD 4600: the depth and band cut saves no measurable time; a third of the vertex copy sits on one instruction

Date: 2026-12-22

Status: **measured, one run each side.** The i5-4570 (HD 4600), 3DMark03 with
vsync on under V9XPROF, main thread, about 1 kHz. Before: boot 574, the
[in-place vertices](2026-12-22-haswell-dx9-vertices-in-place-measured.md).
After: boot 580, with [the cut](2026-12-22-haswell-depth-and-band-cut-in-place.md)
(`0f7224f8`). Evidence:
[`../probe/haswell-depth-cut-profile-2026-12-22/`](../probe/haswell-depth-cut-profile-2026-12-22/).

## Result

The two runs offered nearly the same number of DirectX 9 draws (2,305,656 and
2,315,640) over nearly the same number of samples (586,379 and 583,188), so
the shares can be set side by side.

| Share of the main thread | Before | After |
|---|---:|---:|
| driver, per vertex | 15.3 % | 13.8 % |
| driver, per draw | 24.5 % | 26.2 % |
| both | 39.8 % | 40.0 % |
| GPU wait | 14.7 % | 14.7 % |
| flip wait | 12.8 % | 12.8 % |

Inside those, by function:

| | Before | After |
|---|---:|---:|
| old DirectX 9 path, its own functions | 2.80 % | 0.99 % |
| the cut (`d3d_cut.c`) | - | 0.76 % |
| in-place path | 8.80 % | 11.42 % |
| of it, `v9x_intel_hsw_fetch_copy` | 8.31 % | 10.93 % |

The cut is cheap and the old path shrank, but the draws that moved cost as
much in the copy. The old copy stopped at the first vertex that ruled a draw
out; the new one copies every vertex. The old path's use of functions it
shares with DirectX 7 and 8 is not separated out.

What the change bought is correctness: those draws no longer meet the old
path's two faults, triangles dropped past the band and edges behind the eye
cut wrongly. It is not a speed-up.

The run completed at 1468. Recorded, not compared.

## Where the copy's time goes

35 % of the copy's samples, 3.9 % of the main thread, are at one address: the
compare after the sign bit is masked off x and y. (The build before has the
same peak, 37 %.) The compiler wrote the mask as a one-byte change to a
float in memory, then a four-byte load of it:

```
fstp dword ptr 0x10[esp]
mov  ecx,0x10[esp]
mov  [edx],ecx              ; to the pool
and  byte ptr 0x13[esp],7fH
mov  ecx,0x10[esp]
cmp  edi,ecx                ; 35 % of the samples
```

A load wider than the store before it cannot be served from the store buffer,
so it waits until that store has reached the cache, behind the write to the
pool. That fits the peak, but it is a reading of the code: nothing was changed
and measured. Masking a copy held in a register would avoid it.

## Not established

- That the stall is the cause, or how much of the 3.9 % a fix returns.
- Run-to-run spread: one run each side.
