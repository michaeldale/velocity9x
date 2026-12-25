# The R3E's GPU already runs at 360 MHz, its memory is cached as intended, and its pool is not short

Date: 2026-12-26

Status: **measured on one chip**, `1002:9854` in M-JJN1ZZ (AMD GX-412HC,
remote help), boot 79, the build of `33db6a62`. No driver change came of it.
Evidence: [`../probe/m-jjn1zz-clock-pool-cache-2026-12-26/`](../probe/m-jjn1zz-clock-pool-cache-2026-12-26/).
Follows [the GPU vertices](2026-12-26-mullins-hardware-vertices.md).

## The clock

The VBIOS names 200 MHz as the boot engine clock and lists four levels:

| Engine clock | Divider ID | VID | Voltage (1.55 V less 6.25 mV a step) |
|---:|---:|---:|---:|
| 200 MHz | 44h | 124 | 0.775 V |
| 266.67 MHz | 36h | 122 | 0.788 V |
| 300 MHz | 30h | 116 | 0.825 V |
| 351.22 MHz | 29h | 112 | 0.850 V |

Its GetEngineClock and SetEngineClock, traced on the host, use a divider ID
in SMC register C050008Ch and a ready bit in C0500090h, as Trinity's use
600h and 604h
([record](2026-11-19-trinity-engine-clock-200mhz.md)). `V9XMLSMU` (new:
`tools\diag\mullins_smu_probe_win32.c`) read them, and Linux's
SMU_VOLTAGE_STATUS:

| Register | Value | Reading |
|---|---|---|
| C050008Ch | 28h | 3600 MHz / 10 = **360 MHz** |
| C0200094h | E1h | VID 112, the voltage of the 351 MHz level |
| C0200000h | 4604h | GLOBAL_PWRMGT_EN clear: no DPM |
| C0300E0Ch | 37Ch-37Eh | about 62 C by Linux's `t / 8 - 49`; not checked |

`V9XMLSMU /count` counted engine cycles for 200 ms at the desktop with GRBM
performance counter 0:

| Machine | Counted | Expected |
|---|---:|---:|
| t630 (Carrizo), the control | 479.1 MHz | 480, pinned by the driver |
| M-JJN1ZZ | **359.3 MHz** | 360 from the register |

So the firmware leaves the engine above the top level the VBIOS lists, at
that level's voltage. **There is no higher clock to set at this voltage.**
The VBIOS's system-info table has one more entry, 400 MHz at VID 108, which
no power state uses. It needs the voltage raised through the SMU, and is not
attempted: this is somebody's small PC, reached over the internet.

The divider also did not take a write: 44h (200 MHz) written through the
SMC index pair at 200h read back 28h, and V9XD9 `/gputime` did not move
(shader draws 270.7 ms against 271.1, fills 33.4 against 33.5). Why is not
known.

### Hypotheses the evidence killed

- **The GPU runs at its VBIOS's 200 MHz.** This was inferred from the boot
  clock in the table and from `/gputime` reaching 87 % of the peak worked out
  for 200 MHz. Both the register and the counter say 360.
- **SetEngineClock would raise it, as on Trinity.** That change was written
  and passed its host tests before the register was read. Its target was
  351 MHz, below the clock in force. Withdrawn, not committed.

The 9850 (GitHub issue 86) has not been read.

## The memory pool

256 MiB carve-out: 128 MiB heap, 64 MiB vertex and index buffer span, 4 MiB
ring window at 240 MiB, 60 MiB unused. After the boot's programs up to 3DMark
2001 SE, 2,003 buffers had been created in the span, with 0 refused and 0
waits (the HAL log's `vb-pool 7D3 0 A79 0`). No texture was refused. Neither
pool was short. The counters were not read again after the profiled
3DMark03.

## The caching

- System RAM is write-back up to about 1.73 GiB, where Windows's memory
  ends; the uncached ranges are above it.
- The whole 256 MiB aperture is write-combined by one MTRR (80000000h, mask
  F0000800h), so the heap, the buffer span and the ring window are.
- The register window is uncached, as it must be.
- On the GPU's side the default memory type is cached and only the APE1
  aperture is not (`cik_gpu_init.c`). The memory type each texture and
  buffer descriptor asks for was not checked.

## Where the time goes

3DMark 2001 SE scored **2528** on this build with no frame grabs; the 1781
recorded earlier was a run that wrote ten frames to disk. Its profile is
the CPU's: the driver 49 %, KERNEL32 19 %, D3D8 13 %, waits for the GPU 6
to 7 %.

3DMark03 scored 1511 under the profiler, with one ESC sent during the run.
Shares of one-minute windows:

| From | Waiting for the GPU or the flip | Largest other part |
|---|---:|---|
| 150 s | 38 % | 39 %, copying vertices a draw could not read in place |
| 240 s | 72 % | 13 %, unresolved |
| 400 s, CPU tests | 11 % | 60 %, the software vertex path's conversion |

By then the game tests wait on a GPU already at its top clock. The CPU-side
part left in them is the copy (`v9x_d3d_vi_arena_bytes`). Which draws reach
it, and why their buffers were not resident, was found the same day: long
point lists ([record](2026-12-26-gcn-long-point-lists-in-place.md)). The CPU
tests' 60 % is mostly reading vertices back from video memory, not
converting them
([issue](../issues/2026-12-26-gcn-cpu-reads-placed-vertex-buffers.md)).
