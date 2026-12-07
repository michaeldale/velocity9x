# FX 5200 (NV34) Direct3D throughput: stop feeding the engine over uncached PCI

Date: 2026-12-07. Status: proposed; nothing coded. The baseline is
measured, the costs are profiled, and none of the fixes below has been
tried.

Machine: M-28DFMK (remote help, GitHub 45): Pentium III on a SiS 630,
GeForce FX 5200 PCI (10DE:0322), 128 MiB.
Benchmark: Half-Life 1.1.1.0 `timedemo mwd5`, Direct3D, 1024x768x16,
full screen ([procedure](../../tests/benchmarks/hl1/README.md)). The
owner's install is `C:\Games\Half-Life`; its renderer is OpenGL
(EngineType 2), so set 3 for a run and put 2 back after.
Engine: [d3d_nv34.c](../../src/display32/d3d/d3d_nv34.c) over the
builder in [nv34_3d.c](../../src/chipsets/nvidia/nv34/nv34_3d.c), the
channel in [eng_nv34.c](../../src/display32/engines/eng_nv34.c).
Background: [the 3D plan](nvidia-nv34-3d.md) and
[the HAL record](../decisions/2026-12-07-nv34-direct3d-hal.md).

## The baseline

Boot 47, HAL 2E047598 (branch audit-m28dfmk at c3535ffd, all Phase 4
features on):

| Run | Frames | Seconds | fps |
|---|---:|---:|---:|
| 1 (cold) | 394 | 49.544 | 7.953 |
| 2 | 393 | 48.367 | 8.125 |
| 3 | 393 | 41.309 | **9.514** |
| under V9XPROF | 394 | 47.274 | 8.334 |

Everything was drawn by the engine: the boot's snapshot shows 76,019 draws
and 2.4 M triangles, with 2 refusals, both from V9XD32. There is no
reference figure from NVIDIA's own driver on this machine; getting one
(the owner's original driver, the same demo) would say how far there is
to go.

## Where the time goes

V9XPROF over the profiled run, 86,702 samples. Statics were bucketed by
function against `wdis` listings of the same build's objects; the
report's own names are the previous public symbol, which misleads here.
Evidence: `docs/probe/m-28dfmk-nv34-fx5200-2026-12-06/hl1/`.

| Share | Where | What it is |
|---:|---|---|
| 34.6 % | eng_nv34 `v9x_nv34_emit_words` | CPU writes of the push buffer, in video memory, uncached |
| 12.8 % | eng_nv34 `v9x_nv34_read32` | register reads, mostly the idle polls |
| 5.2 % | d3d_nv34 `v9x_d3d_nv34_swizzle` | CPU rebuild of textures' swizzled copies |
| 2.6 % | nv34_3d spread, swizzle_index, log2 | the same rebuild's address arithmetic |
| 3.0 % | d3d_nv34 `v9x_d3d_nv34_colour` | each D3DCOLOR made four floats |
| 1.2 % | d3d_nv34 `v9x_d3d_nv34_vertex` | vertex assembly |
| 1.5 % | nv34_3d `v9x_nv34_3d_word` | the builder's word appends |
| ~8 % | KERNEL32 and the rest of the HAL | |
| 8.1 % | HL.EXE | the game |

Why the first two are large, from the code (2026-12-07):

- **Uncached writes.** The push buffer is 32 KiB at the top of video
  memory (reserve offset 7EF0000h), written through BAR1.
  Write-combining over BAR1 froze this machine
  ([no-shadow freezes](../decisions/2026-12-06-nv34-no-shadow-freezes.md)),
  so every word is a single uncached PCI write.
- **Many words a draw.** Every draw sends the builder's whole init
  (DMA slots, viewport and clip, two identity matrices, the 32-word
  stipple, the render target), the fragment program select, the
  texture units, depth, blend and alpha state, then the vertices.
  Every vertex is five 4F attributes (colour, specular, texture
  coordinates, the fog carrier, position): 25 words, 30 with a second
  stage. The program itself is rewritten into video memory every draw.
- **Idle waits.** The channel is shared with GDI's 16-bit arm, and the
  rule both sides follow is "wait for the engine to be idle, then write
  at PUT" (`v9x_nv34_emit_words` assumes GET is at PUT). Each send of
  up to 10 triangles waits that way, so the CPU and the engine never
  overlap.

## Phases

Each phase is one change and one measurement: mwd5 best of three, plus
V9XD32, V9XDDP and V9XGDI to show nothing broke, plus a V9XPROF run when
the share moved. One restart per HAL install; one GitHub line before it,
nothing else.

### Phase 0: count the words

Diagnostics counters in eng_nv34 and d3d_nv34: words emitted (split into
init, state, program and vertex), idle waits and their poll iterations,
swizzle rebuilds and their bytes. No behaviour change. It turns the
profile's shares into numbers per frame, which every later phase needs
to show its effect.

### Phase 1: send less state a draw

- Send the builder's init once per bring-up and after anything that can
  disturb it, rather than every draw, and keep a shadow of the last state
  sent so a draw sends only what differs. Open question: what GDI's 2D
  arm and the 2D opening leave changed in PGRAPH between two 3D draws.
  Measure it with a V9XN343D variant (2D ops between two 3D batches
  sharing one init) before relying on it.
- Keep a small cache of fragment programs in the reserve's second half,
  keyed by the builder's key, and switch FP_ACTIVE_PROGRAM instead of
  rewriting. Mesa re-sends the select after a rewrite because the engine
  does not re-read; switching offsets avoids both.

Low risk, host-testable (the state diff is pure). Expected: most of the
init's words go.

### Phase 2: fewer words a vertex

Colour and specular as one packed word each (the 4UB attribute form) and
texture coordinates as 2F, against 4F for all five today: about 13 words
a vertex instead of 25. The packed and 2F methods are in nv30-40_3d.xml.h
but not measured on this card: a V9XN343D region per form first (packed
colour order is the usual trap). This also removes the 3 % colour
conversion.

### Phase 3: stream within a draw

Keep the "idle, then write at PUT" rule at the start of each HAL call,
so GDI's arm sees nothing new. Inside one call, though, write batches
one after another while the engine runs, waiting only for room: track
GET against the 32 KiB ring and wrap with the jump the buffer already
uses. GDI cannot run in the middle of a HAL call (the Win16 lock), so
the protocol between the two sides does not change. This should remove
most of the idle polls.

### Phase 4: the push buffer in system memory

A PCI DMA object over locked, physically known system memory (the
mini-VDD's job: allocate and lock pages, report their physical
addresses, at boot, in the style of the existing VxD services), with the
channel's push buffer there. CPU writes then go to cached RAM and the
engine fetches over PCI. This is the largest change: a new mini-VDD
service, a new DMA object, and the 16-bit arm writing to the same place.
It was already on the owed list before this profile. Do it after
Phases 1-3 have shown how much is left.

### Phase 5: texture rebuilds on the engine

The CPU builds each texture's swizzled copy by reading video memory
uncached (4.4 MB/s) and writing it back; Half-Life rewrites its
lightmaps every frame. Options:
- the engine's SIFM swizzle, as the 3D plan already proposes;
- keep the application's levels in system memory, so the rebuild reads
  cached RAM and only writes over PCI;
- RECT (linear) textures, for those whose filtering and addressing
  allow it.
Phase 0's counters say how many bytes a frame this is.

## Risks

- **Phase 1:** a state shadow that is wrong after a 2D operation gives
  wrong pixels rather than a failure. Measure first, and keep a forced
  full re-send for any state the measurement did not cover.
- **Phase 3:** GET tracking against a wrap is where hangs come from.
  Bound every wait and keep the existing timeout and trace paths.
- **Phase 4:** a DMA object over system memory that the engine misreads
  can hang the machine, and the owner power-cycles it. Probe it with
  V9XN343D before the HAL relies on it.
- **The machine:** write-combining stays off; nothing here may re-enable
  it.

## Not in scope

- OpenGL and Glide through the engine (the 3D plan's Phase 5).
- Pixel shaders and hardware T&L.
