# HD 4600: writing a dynamic texture through DirectX 9 is 80 times slower than through DirectX 7

Date: 2027-01-01. Measured on the i5-4570 (W9QI5A83), Windows 98 SE, 640x480 at 16 bits, by
dispbench.

Status: fixed in 1.15 development and measured on the i5-4570, at the end. Not run on another PC.

## Measured

`TexUpload.Lock`: lock a 256x256 16-bit texture in video memory, write every texel, unlock.
Through DirectX 9 it is in the default pool with dynamic usage.

| Driver | DirectX 7 | DirectX 9 |
|---|---|---|
| 1.11.0, 2026-12-22 | not run | 33 MB/s |
| 1.15 development, 2026-12-31 | 2,587 MB/s | 33 MB/s |
| 1.15 development, 2027-01-01, two runs | 2,591 and 2,577 MB/s | 33 and 33 MB/s |

Through DirectX 9 one texture takes 4 ms. The HAL's time buckets for the engine are zero
meanwhile, so it is the processor's writes.

Other cards on 2026-12-31 write as fast through both: t630 4.8 and 4.7 cycles a byte, GMA 950 4.2
and 4.3, RTX 3080 2.1 and 1.8, HD 7570 2.1 and 2.1. The HD 4600 takes 1.2 and 96.6.

## What it looks like

96.6 cycles a byte is this machine's speed for uncached writes:
[97.15 before write combining](../decisions/2026-10-28-haswell-pat-write-combining.md), 1.23 after.
So the DirectX 9 texture seems to lie at an address that write combining does not cover. Not
checked: which address the lock returns.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi5a83-hd4600-v9x -Environment metal -EndpointHost <guest> -Tools DB3D,DB3D8 -Db3dDepths 16
```

Evidence: dispbench `docs/results/w9qi5a83-hd4600-v9x`, runs `20261222-091835` and
`20261231-145938`. The runs of 2027-01-01 are not kept there.

## Cause, measured the same day

DirectDraw maps the aperture a second time for Direct3D 8 and 9, and our write combining is not on
that mapping. DirectX 8 is as slow for the same reason.

`V9XALIAS` (`tools/diag/lock_alias_win32.c`, new) reads the page-table entries through `PFRM.VXD`.
Boot 728, main `7d9044766`, 1024x768x16 desktop, windowed, a 256x256 R5G6B5 texture. One full run,
and the DirectDraw rows twice with the same answer.

The BIOS makes the aperture uncached by MTRR, so only a page whose entry picks PAT entry 4 is
write-combined:

| Mapping of `E0000000` | Linear | Size | PAT entry |
|---|---|---|---|
| The driver's | `E5BE7000` | 64 MiB | 4, write-combined |
| DirectDraw's | `93782000` | 256 MiB | 0, so uncached |

One DirectDraw texture, physical page `E018C000`, locked both ways:

| Lock | Address | 16-bit writes | 32-bit writes |
|---|---|---:|---:|
| plain | `E5D73000` | 0.78 cycles a byte | 0.38 |
| with `DDLOCK_NOSYSLOCK` | `9390E000` | 98.30 | 48.37 |

Through the runtimes:

- **DirectX 9 `LockRect`**, dynamic: an address in DirectDraw's mapping, 99.52 cycles a byte. A word
  written there reads back through the driver's mapping, so it is the same memory.
- **DirectX 8 `UpdateTexture`**: 49.16 cycles a byte, and managed textures sent by `PreLoad` 49.42.
  `UpdateTexture` took the written pages in DirectDraw's mapping from 0 to 33 and added none in the
  driver's. The managed texture added none to either, perhaps since it took the same memory; its
  speed is the evidence there.
- **DirectX 9 `UpdateTexture` and managed textures** are queued and copied by the driver through its
  own mapping (18 more pages written), so they are not affected. Their times in the report are of
  the queueing alone.

So every DirectX 8 texture upload of this kind is slow, not only DirectX 9's dynamic ones. No game
was measured.

### What it rules out

Handing out our own address from `Lock` does not help. The driver already does so for L16
(`v9x_d3d_lock_address`), and the program still got one in DirectDraw's mapping (`95782000`, 98.98
cycles a byte): the runtime translates it.

### Not known

- Other PCs that write-combine by page (`PatWrite=ok` with `MtrrWrite=refused`: Ivy Bridge, Sandy
  Bridge, the GT 630) should have it. None was run. A working MTRR covers both mappings.
- A fix: DirectDraw's mapping would need the same page type, each time it is made. It comes with the
  DirectDraw object and was gone after the object was released. `DDRAWI.H` has its address in
  `phaiHeapAliases`, a private field; not read here.

```
./scripts/build-lock-alias-probe.ps1
./scripts/build-page-frames.ps1
```

Both files go to `C:\V9XDIAG`; run `V9XALIAS.EXE` with 7, 8 and 9. Evidence:
[report](../probe/hd4600-lock-alias-2027-01-01/V9XALIAS.TXT) (its first section is an earlier build
that skipped part of the map) and
[the boot's record](../probe/hd4600-lock-alias-2027-01-01/V9XBOOT.INI).

## Fixed, the same day

The driver gives DirectDraw's mapping the page type its own has.

- **Finding it** (`ddhal_alias.c`, `heap_alias.c`): DirectDraw's global object points to a list of
  its mappings at offset 5E4h. It read the same through DirectX 7, 8 and 9, and its rows match the
  page tables. Each row's `fpVidMem` is a physical address, so the row that holds the frame buffer
  is the one wanted.
- **When**: at `Lock` and `CreateSurface`, if the list or the program is new, and otherwise once a
  second. DirectDraw makes the mapping again at the same address, and nothing tells the driver.
- **Typing it** (`V9xMini_Pat_Alias` in the mini-VDD, a Win32 call): only pages that map the memory
  the driver has already covered. The field is DirectDraw's private one, so a wrong value there must
  not reach the registers or system memory. Where an MTRR does the work nothing is asked again until
  the next session.

It is in every family's driver, since they share the route.

### Measured

Boot 729, `50e0c1ce0-dirty` (this change), against boot 728. Cycles a byte, 256x256 R5G6B5:

| | Before | After |
|---|---:|---:|
| Probe, DirectX 9 lock, 16-bit writes | 98.52 | 0.78 |
| Probe, DirectX 9 lock of L16 | 97.90 | 0.78 |
| Probe, DirectX 8 `UpdateTexture` | 49.16 | 0.24 |
| Probe, DirectX 8 managed, `PreLoad` | 49.42 | 0.24 |
| dispbench DirectX 9 `TexUpload.Lock` | 97.05 | 1.26 |
| dispbench DirectX 8 `TexUpload.Lock` | 49.64 | 1.45 |
| dispbench DirectX 8 `TexUpload.Blt` | 48.23 | 0.23 |

The mapping's first 64 MiB, which is what the driver covers, now pick PAT entry 4. The other 192 MiB
are as they were.

No other row of dispbench's DirectX 8 and 9 runs moved by more than a tenth (617 rows), but for
DirectX 8's `Flip.Vsync`: 53 million cycles is one refresh, and the run before had 17. All rows that
were verified still are. V9XD32 passes whole, and V9XD9 and its `/hwvs` have the failures they had
([filed](2026-12-30-hd4600-float-copy-and-fog-rows.md)) and no new one. `run-checks` passes.

**A run that looked like a loss:** the first DirectX 9 run after the restart filled at half speed
(2.80 cycles a pixel for 1.41). The next one did not, nor either DirectX 8 run, and the runs of
2026-12-22 on 1.11.0 have the same 2.83. So the two speeds are older than this; what picks one is
not known.

### Not known

- No game was run, so what this is worth in one is not measured.
- The other PCs on this route, as above, have not run it.
- A program that changes the mode while it holds a lock was not tried.

Evidence: [the probe after](../probe/hd4600-lock-alias-2027-01-01/V9XALIAS-fixed.TXT), and
dispbench [before](../probe/hd4600-lock-alias-2027-01-01/before-dx9.TXT)
([DirectX 8](../probe/hd4600-lock-alias-2027-01-01/before-dx8.TXT)) and
[after](../probe/hd4600-lock-alias-2027-01-01/after-dx9.TXT)
([DirectX 8](../probe/hd4600-lock-alias-2027-01-01/after-dx8.TXT)).

## Benchmarks, the same evening

Vsync off, this fix against the driver before it: 3DMark 2001 SE 27,375 and 27,340, 3DMark03 2,915
and 2,916. No gain in either. AquaMark 3 is 7 % slower on the newer driver, and as slow with this
fix switched off in the same file, so not by it:
[its own record](2027-01-01-aquamark3-terrain-destroy-scans.md).
