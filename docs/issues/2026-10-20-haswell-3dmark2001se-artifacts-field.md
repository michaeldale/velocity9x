# Haswell, a tester's HD 4600: artifacts in 3DMark 2001 SE (report V9X-D9VZS6)

Date: 2026-10-20. Status: open. Not reproduced; nothing changed.

Source: report V9X-D9VZS6 from V9XTRACE's upload, filed 2026-10-20
05:20, no contact address. Evidence:
[`../probe/field-hsw-gigabyte-3dmark-2026-10-19/`](../probe/field-hsw-gigabyte-3dmark-2026-10-19/)
(the four attached files, unmodified, hashes checked against the
server's).

## The machine

| | |
|---|---|
| IGD | `8086:0412` rev 06 (HD 4600), SUBSYS `1458:D000` (Gigabyte), bus 0 dev 2 fn 0 |
| Windows | 98 SE (4.10.2222 A), DirectX 9.0c runtime (4.09.00.0904), 2 GiB |
| Driver | 0.20.0 `16503bf2`, all binaries agree; updated from 0.19.0 by V9XUPD (`State=committed`) |
| Desktop | 1024x768x32 through VBE mode `0118`, pitch 4096 |
| CPU | not recorded; the TSC ran at 3.19 GHz over the window, as on our i5-4570 |

This is not the i5-4570 in `docs/STATUS.md` (a Dell); it is the first
HD 4600 outside this project.

## What the tester reported

In the report's own words: "artifacts in 3dmark 2001se, poor performance
and skipped bump mapping in 3dmark 2000, Occasional lag on UI elements
and mouse dragging on the desktop in 32bpp, cant change display refresh
rate". No screenshot, no test name, no settings.

Only the first is new. The other four are recorded as already explained,
below, and are not what this record is open for.

## What the snapshot shows

One snapshot, `V9XSNA1.INI`, taken at 20:07:08, 929 s after boot. The
timers cover 849 s from the first D3D call. 3DMark 2001 SE ran from
43.4 s to 448.0 s of uptime (21 D3D contexts), 3DMark 2000 from 542.7 s
to 921.3 s (5 contexts). Both processes ended normally (`WatchNEnded=2`);
no fault, no message box.

Clean:

- 0 engine FIFO or idle timeouts, 0 resets, 0 ring-space timeouts; the
  engine was still valid at the dump (`EngineFlags=1`), so no render-wait
  timeout quarantined it.
- 26 contexts and 27,118 textures created, all destroyed.
- 0 textures refused for format, shape, bounds or caps; 0 DP2 records
  unparsed or malformed; 0 FVFs refused; 3,964 of 3,964 Z buffers
  accepted.
- 12,814 flips handled, 12,792 taken at the done poll, 0 declined.

The two counters that bear on artifacts:

1. **4,863 batches refused by the engine** (`BatchesEngineRefused`), of
   2,769,434 batches sunk (0.18%). The core returns `DD_OK` for these
   and draws nothing (`d3d_core.c`, each `batches_engine_refused`
   site), so each is a hole in a frame. It is not a mapping refusal:
   `v9x_d3d_hsw_draw_batch` counts those in `M64Policy00`-`19`, and all
   twenty are 0, as is `M64PolicyLast`. That leaves the other `return 0`
   paths in `v9x_d3d_hsw_draw_batch` (not ready, a blitter or render
   wait, the state write, the workload build, the submit) and whichever
   core path refuses before the engine is called. The Haswell path has
   no counter that names the site, so the snapshot cannot say which.
   Which 3DMark test the refusals fall in is also unknown: the counters
   cover both runs.
2. **Mip chains sampled at level 0.** 46,938 of 2,521,865 chain checks
   found a level not where `v9x_intel_hsw_miptree` puts it
   (`MipGapOffset`, last expected `0xE6D52000`, actual `0xE6793000`);
   each such texture is sampled at level 0 with no mip filter
   (`d3d_hsw.c`, `v9x_d3d_hsw_mip_levels`). 10,851 tree placements were
   declined, the last for reason 4, `V9X_D3D_PLACE_ALLOC`: the heap had
   no room for the block. Level-0 sampling gives shimmer and aliasing at
   a distance; whether the tester calls that "artifacts" is not known.

Not looked at further here: `D3dTargetPitch=2112` for a 1024-wide target
(2048 + 64). `v9x_intel_hsw_surface_2d` accepts it, so it does not
explain a refusal.

## The other four symptoms, as the snapshot and source explain them

- **Poor performance.** 51% of the window was inside the engine draw:
  2.77M batches at about 158 µs, 54 triangles each. About 77 µs a batch
  was the two synchronous render-engine waits (`TimeRenderDrain`, 5.56M
  calls; `AsyncEnabled=0`) and about 59 µs the vertex copy
  (`TimeRingWrite`). `V9XBOOT.INI` shows the explicit UC MTRR over
  `E0000000` and the refused write-combining plan (`r=11`) recorded in
  `docs/decisions/2026-10-18-haswell-batch-cost-uncached-kernel-build.md`.
  The same cost on a second machine; nothing new.
- **3DMark 2000's bump-mapping test skipped.** By design:
  `d3d_core.c` reports `wMaxSimultaneousTextures = 1` and the HAL offers
  no DOT3 or EMBM. `Dp2Stage1States=0` agrees.
- **Desktop lag at 32 bpp.** `GdiAcceleration=none`: GDI is drawn by the
  CPU, into the same uncached aperture. Listed in `docs/STATUS.md`.
- **No refresh-rate choice.** `ModeSwitching=vbe-lfb`: the video BIOS
  sets the mode and its timing. Listed in `docs/STATUS.md` ("Modes are
  the video BIOS's").

## Next

Without a contact address the tester cannot be asked for the test name
or a screenshot. Two things would let the next report answer it:

- a per-site refusal counter on the Haswell batch path, so
  `BatchesEngineRefused` names its cause;
- a 3DMark 2001 SE run on the i5-4570 at 1024x768x32, with a snapshot
  before and after each test, to see which test the refusals and the
  declined trees fall in and what is on screen there.

## 2026-10-20: the heap is 16 MiB on every HD 4600

The declined mip trees' last reason, `V9X_D3D_PLACE_ALLOC`, is
`DDHAL32_VidMemAlloc` returning nothing: DirectDraw's heap was full
(`d3d_place.c`, `v9x_d3d_place_block`). The heap is sized by
`v9x_vbe_vram_bytes`, which `v9x_vram_usable_bytes` (`enable16.c`)
clamps to the DPMI mapping, and the Intel family maps 16 MiB of GMADR
(`intel_hw16.c`, `0x00ffu, 0xffffu`). `V9XBOOT.INI` shows it:
`VddReserve ... vram=16777216` beside `VbeController ... mem=1023`
(64 MiB from 4F00h). Our i5-4570 reads `vram=16777216` too, against
32 MiB stolen.

The benchmark ran at 1024x768x16 with three buffers: the flip offsets
are 0, `0x0018C000` and `0x00318000`, each 2112 x 768 bytes
(`D3dTargetPitch=2112`), and the Z buffer follows at `0x004A4000`,
2048 x 768. That is about 6.2 MiB, which leaves about 10 MiB for every
texture 3DMark 2001 SE loads. So a texture-heavy test running out of heap is
the expected outcome on this driver, not a fault. Nothing measured says
whether the heap running out caused what the tester saw.

Not changed. The Haswell engine reserve sits at aperture `1800000h`
(24 MiB, `docs/plans/intel-haswell-direct3d.md`), above the 16 MiB
heap. The 945GSE and 915GM share this table entry, and their stolen
memory is 8 MiB on the machines measured. Mapping more of the aperture
on the HD 4600 alone would be per-chip hw16 data, and the reserve
would have to move above whatever is mapped. That is a design
decision, not taken here.

## 2026-10-20: reproduced on the i5-4570; the refused batches were kernels too big for their slot

3DMark 2001 SE (build 330, default benchmark: 1024x768x32, Z24, 16-bit
textures, D3D software T&L) installed on the 4570 with DirectX 9.0c
(Dec 2005), as the tester had. Evidence:
[`../probe/hsw-4570-3dmark2001se-2026-10-20/`](../probe/hsw-4570-3dmark2001se-2026-10-20/).

- **Boot 46** (build `a3825fa3-dirty`): 5,191 batches refused, the
  tester's 4,863 again. The per-site reasons added this morning put all
  of them at reason 13, `REFUSE_STATE`. Score 805. Game 3 (Lobby) draws
  its walls and floors as a mosaic of wrong texels
  (`lobby-shot07.png`).
- **Boot 47** (reason 13 split by block): all 4,979 were the kernel
  failing to build, not a surface, sampler or colour block.
- **The cause**, checked on the host for every description: a kernel
  slot was 512 bytes, 96 dwords after the prefetch margin. Each
  Direct3D stage with specular and fog needs 112, diffuse with both
  100, and the largest two-unit kernel 140. So every draw with
  specular and fog was refused and drew nothing. 0.20.0 has the same
  slot size.
- **The fix**: 48 slots of 768 bytes (160 dwords), one per
  description, with the batch area halved to make room
  (`intel_hsw.h`). A host test now builds every description at that
  capacity, and failed first on the same 21 descriptions.
- **Boot 48** (the fix): **0 refused batches**, no timeouts. Score 795.

Still open:
- **The Lobby mosaic is unchanged** after the fix (shots 7-10 of
  boot 48). Dragothic's buildings show it too. So the tester's
  "artifacts" are at least two faults, and the refusals were only the
  holes. 53,694 mip chains still have a level out of place
  (`MipGapOffset`), and 7,038 mip trees were declined for heap room.
- One scene in the vertex-shader test is cut by a diagonal edge
  (`shot13-cut.png`), with no refusal behind it.

## 2026-10-20: the mosaic was the wrong texture coordinate set

3DMark 2001 SE's DrawPrimitives2 stream set stage 0's
`D3DTSS_TEXCOORDINDEX`: bit 11 of `Dp2SettleTss` (`0x12813`), boot 48.
The driver ignored that state, and `v9x_dp2_fvf_convert` always copied a
vertex's set 0. The Lobby is lightmapped, and its passes draw from
vertices that carry two coordinate sets, so the pass asking for the
other set was sampled with set 0's coordinates instead.

The fix is in the shared core, not the Haswell engine:
- `d3d_dp2.c`: the layout records every set's offset;
  `v9x_dp2_fvf_convert_set` takes the stage's set, and reads set 0 for
  a set the vertex lacks.
- `d3d_core.c`: stage 0's `TEXCOORDINDEX` (its low word) is kept in the
  context and used for every converted vertex.

The host test (two-set and one-float-set FVFs) failed first against a
stub that ignored the set.

**Boot 51** (build `03850501-dirty`): the Lobby's walls, floor and
lightmap shadows draw correctly (`lobby-boot51-texcoord.png`), and so do
Dragothic's buildings (`run-frames-boot51-texcoord.png`). 0 refused
batches, no timeouts; score 796.

Still open:
- The vertex-shader scene's diagonal cut (shot 13 of boot 51).
- A column of striped garbage in shot 16 of boot 51. It is one of the
  four Pro tests that registration added, and which test it is was not
  read.
- Other chips' DirectX 8 paths take the same fix. None has run it.

## 1.0 re-read, 2026-11-26

Stays open for 1.0 and is named in the README's known issues. The
diagonal cut and the stripe are named in the README's HD 4600 entry.

## Not seen on 2026-12-11; closed

The i5-4570, boot 472: driver main `a0d9f43f`, HAL `f8dadb4a-dirty`
(PS 3.0 and framebuffer alpha on Haswell), the same 3DMark 2001 SE
settings as boot 51 (1024x768x32, compressed textures, D3D software
T&L, all 21 tests). Completed, **4416**
([score](../probe/hd4600-3dmark2001se-2026-12-11/score.png),
[per test](../probe/hd4600-3dmark2001se-2026-12-11/results.png)). A
screenshot every 6-8 s through the run
([sheet 1](../probe/hd4600-3dmark2001se-2026-12-11/run-sheet1.png),
[sheet 2](../probe/hd4600-3dmark2001se-2026-12-11/run-sheet2.png),
[log](../probe/hd4600-3dmark2001se-2026-12-11/shots-full-run.txt)):

- **The diagonal cut** was in High Polygon Count (boot 51's shot 13
  sits between its title and the Vertex Shader title). Both frames
  caught of it now (shots 043 and 045, 1 and 8 lights) fill the screen
  with no edge.
- **The stripe:** boot 51's shot 16 came after the Vertex Shader title
  and before Point Sprites' horse, so it was in Vertex Shader, Pixel
  Shader or Advanced Pixel Shader, not in a Pro test as written above.
  In this run Vertex Shader (shot 051) and Advanced Pixel Shader (056,
  057) are whole; Pixel Shader's two shots (053, 054) were all black,
  at 57.8 fps. Run again alone, the Pixel Shader test showed its water
  and sun in four shots and Advanced Pixel Shader in five
  ([alone](../probe/hd4600-3dmark2001se-2026-12-11/pixel-shader-alone.png)),
  so the black shots are taken as the capture landing between frames,
  not a fault; that was not proved.
- The Image Quality (Pro) tests draw one frame each and none was
  caught.

Sampling every few seconds cannot show a fault that lasts a frame or
two. Closed on what was seen; the October fault is not reproduced,
and which change removed it was not established.
