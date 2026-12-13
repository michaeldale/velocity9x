# GMA 950 netbook (Atom N280): -ox on the Gen3 files moves neither 3DMark 2001 SE nor DB3D; the hot code there was already optimised

Date: 2026-12-13

Follows [2026-12-13-haswell-hal-ox.md](2026-12-13-haswell-hal-ox.md),
where `-ox` on the Haswell path cut DB3D's CPU rows by about 10 % on an
i5-4570 but did not move 3DMark 2000, which was held at the refresh.
Michael asked for the same test on the slowest CPU we can reach, with
3DMark 2001 SE as the heavier CPU load.

## The machine

Of the machines online on 2026-12-13 (run-release-checks `-List`), the
slowest CPU is M-7V636C's Pentium II 333 (RIVA 128ZX), which has no
3DMark installed and a DirectX 5-class card. The next is the netbook
(HP Mini 110, Atom N280, GMA 950 945GSE, boot 420 onwards), which has
3DMark 2001 SE. It runs `[Velocity9x] VSync=2` (flips unsynced), desktop
1024x576x16; 3DMark 2001 SE at 640x480x16, D3D software T&L, all 17
tests. Evidence: [netbook-hal-ox-2026-12-13/](../probe/netbook-hal-ox-2026-12-13/).

## The two HALs

| HAL | Build id | -ox objects | Size | SHA-256 |
|---|---|---|---|---|
| baseline | e50ba1fa-oxbase | the 22 of today's list | 1,744,384 | 5178A46D... (the Haswell record's baseline) |
| variant | e50ba1fa-oxtest2 | the 22, the Haswell record's 15, and every Gen3 object (`d3d_i9xx`, `d3d_i9xx_target`, `eng_i9xx`, `i9xx_*`) | 1,755,136 | 0CAEF0B2... |

Each installed alone by WININIT rename and `reset`, hash matched; the
baseline went back afterwards. The variant built without warnings and
passed the host tests.

## Runs

Per HAL: 3DMark 2001 SE's benchmark under V9XPROF for a fixed 361 s from
the Benchmark click (Car Chase and the start of Dragothic), V9XTRACE
snapshots around it, then dispbench (DBCAPS, DB3D, DB3D8 at 16 bpp).

The first baseline 3DMark run stopped 41 s in on a "3DMark Error"
dialog (288 flips); its text was not captured, the runner having killed
3DMark first. A rerun on the same HAL without a reset ran the whole
window. The variant's run never showed the dialog.

## Results

| | baseline | -ox variant |
|---|---:|---:|
| flips in the 361 s window | 3,449 | 3,474 |
| DrawPrimitives2 calls | 41,029 | 41,209 |
| V9XHAL share of samples | 55.5 % | 55.0 % |
| DB3D CPU rows, median change | | -1.7 % (-8.7 % to +5.8 %, 97 rows) |
| DB3D8 CPU rows, median change | | -0.7 % (-11.1 % to +18.6 %, 95 rows) |
| fill rows | | 0 % |

The frame count moved 0.7 %; dispbench's CPU rows scatter both ways
around zero. One run each. Read as no measurable change.

## Why, from the profile

The netbook is CPU-bound in 3DMark 2001 SE, as the Haswell machine was
not: 55 % of samples are in the HAL, 12.5 % in D3D8.DLL. But the HAL's
compute is mostly in objects that were already `-ox`:

| Object (baseline samples) | already -ox | baseline | variant |
|---|---|---:|---:|
| `d3d_i9xx` (mostly `render_drain` and the ring submit: waiting) | no | 63,424 | 60,396 |
| `d3d_dp2` | yes | 29,682 | 29,480 |
| `d3d_core` | yes | 23,841 | 24,410 |
| `vga_scanout` (`set_display_start`) | no, not in the variant | 15,075 | 15,533 |
| `r3d_records` | yes | 11,307 | 12,029 |
| `i9xx_float` | no | 11,123 | 11,293 |
| `i9xx_3d_decode` | no | 9,630 | 9,703 |
| `r3d_clip` | yes | 8,969 | 8,592 |
| `i9xx_vertex`, `i9xx_multitex` | no | 5,825, 4,471 | 5,799, 4,201 |

The Gen3 objects the variant optimised hold about 9 % of samples, and
they did not shrink: `i9xx_float`, `i9xx_3d_decode` and `i9xx_vertex`
are within 2 % of the baseline. Why `-ox` did nothing for them is not
looked into (they may be short leaf functions whose code `-ox` barely
changes). Objects are by nearest public symbol, so statics can land in a
neighbour.

## What it says

- `-ox` helps where unoptimised code is the hot path: the Haswell
  engine's batch building (about 10 % of DB3D's CPU time). On the GMA 950
  the hot path was optimised already, in 2026-10, by the list the build
  script carries, and the rest is waiting or core code.
- For the GCC question this narrows it: on a CPU-bound slow machine the
  time is in `d3d_dp2`, `d3d_core`, `r3d_records` and `r3d_clip`, all
  Watcom `-ox` today. A compiler comparison would compile those four.
- DB3D8 on the variant died at teardown after its last test passed, as
  on the HD 4600
  ([issue](../issues/2026-12-13-hd4600-db3d-dies-at-teardown.md)); the
  baseline's run completed. So that death is not Haswell's alone.

Gates: `build-host.ps1` on the variant; `check-tree.ps1`. The `-ox` list
change is not committed.
