# HD 4600: draw DirectX 9 vertices where the runtime left them

Status: proposed 2026-12-22. Step 0 done the same day: the vertex fetch
reads the runtime's layout exactly, indexed, from the engine's area, the
heap and the pool
([record](../decisions/2026-12-22-haswell-vertex-fetch-reads-the-runtimes-layout.md)).
Steps 1-5 built and measured the same day, with the arena recommended
below
([record](../decisions/2026-12-22-haswell-dx9-vertices-in-place-measured.md)).
Step 2 became two fixed halves of the arena, one per pipeline slot, since
only one batch is ever outstanding; with no arena a draw uses its slot's
own area. The depth cut followed the same day, on the CPU and with the guard
band, for the crossing triangles only
([record](../decisions/2026-12-22-haswell-depth-and-band-cut-in-place.md)).
Claims about the tree cite `c54766e6`.

Machine: the i5-4570, HD 4600 (`8086:0412`).

## Why

A profile of 3DMark03
([record](../decisions/2026-12-22-haswell-3dmark03-vertex-profile.md))
puts 38.7 % of the main thread in the driver handling vertices the
runtime has already transformed, and 64-67 % in the heaviest windows. The
runtime's own vertex processing is 5.5 % at most. So this comes before a
vertex shader translator for the EU, which would need it underneath.

For each triangle under a pixel shader the CPU now:

1. converts its vertices to the wide form, 48 floats each, with a cache
   (`v9x_d3d_ps9_wide_vertex`; the 1.x table's `v9x_d3d_ps_wide_vertex`);
2. expands indices, so a vertex shared by six triangles is written six
   times;
3. adds the half-pixel offset and tests the guard band
   (`v9x_d3d_hsw_guard`);
4. writes 576 bytes to the batch's vertex area.

A slot's vertex area is 28 KiB (`V9X_HSW_PIPE_VERTEX_BYTES`), so a batch
holds **49 triangles** (fewer when constants are pulled). A mesh of 1,000
triangles is 21 batches, each a whole pipeline setup and a wait for a
slot. The GPU wait (9.1 %) and some of the per-draw work (17.3 %) come
with that; how much was not measured.

## What is already there

- **The core half.** `v9x_d3d_ps9_fetch` offers a draw to an engine's
  `draw_shader9_fetch`: a plan of where each of the twelve quads lies in
  the runtime's vertex, the vertices used, and 16-bit indices rebased to
  them. It splits a draw the engine calls too large, and falls back to
  the CPU path on a refusal. GCN has run it since 2026-12-21.
- **ps_1_1.** The core files a DDI 9 context's ps_1_1 in the 2.0 table
  when the engine has `draw_shader9_fetch`, so giving Haswell the entry
  moves those draws too. `hsw_ps20.c` already builds 1.2-1.4.
- **No vertex shader is needed.** Today's wide draws run with the vertex
  stage off: the vertex fetch writes the whole record (header, position,
  eleven attributes) and the kernels interpolate it. The same can come
  from the runtime's layout, one element a quad.
- **Packets.** `v9x_intel_hsw_vertex_buffer`, `_vertex_elements` (with
  per-component store 0 or 1.0) and `_index_buffer` (16-bit).

## Design

- **Elements.** Each quad the plan loads becomes a VERTEX_ELEMENT at its
  offset, in the format of its declaration type: FLOAT1-4 as R32 to
  R32G32B32A32_FLOAT, D3DCOLOR as B8G8R8A8_UNORM. Absent components and
  quads take the CPU's defaults by component control: coordinates and
  specular (0, 0, 0, 1), diffuse (1, 1, 1, 1). Fog from the specular
  alpha is its own element, the one byte as R8_UNORM into x. A type with
  no format on the chip refuses the draw.
- **The copy.** The vertices are copied once, unconverted, into memory
  the GPU reads. The runtime's buffers are system memory, written again as
  soon as DrawPrimitives2 returns, so they cannot be read directly.
- **Where.** A vertex ring of its own, since 28 KiB a slot would refuse
  most meshes. Size and place are step 0's; the engine reserve is 320 KiB
  in all. Each region is held until the sequence of the batch that reads
  it is stored back, as the slots are.
- **Indices** go into the same ring, padded to the cache line the packet
  wants. Shared vertices are then transformed and stored once.
- **Half a pixel.** The scan below reads x and y while it copies, so the
  copy writes them back with the offset added. (As first written, this
  asked the pipeline for the offset, on the mistaken ground that vertices
  no longer pass through the CPU.) Measured exact in step 0.
- **The guard band.** Drawing coordinates past 8,192, or a triangle that
  spans more, need the CPU's clip today. The first version scans x and y
  of the vertices used while copying them: all within the limit and the
  whole draw spanning less than it goes in place; anything else goes the
  CPU way. That scan is one pass over vertices, not three a triangle.
- **Depth.** Under the depth cut (`fetch.z_clip`), the same scan checks z
  in [0, 1] and sends the draw to the CPU otherwise. On the t630 that cost
  112,344 draws of 3DMark03 at one point, so the refusals are counted by
  reason from the start; a GPU depth cut is step 5 if they matter.

## Steps

0. **Questions first** (measurement branch, the 4570). *Done 2026-12-22,
   boot 569: every row exact, the control different.* As planned, each
   with a pixel readback:
   - the half-pixel offset by each route above, against today's draw;
   - D3DCOLOR as B8G8R8A8_UNORM and the lone alpha byte as R8_UNORM in a
     vertex element, by value;
   - where a ring of 1-2 MiB can live (a larger reserve, or the texture
     pool's mapping), and that the CPU's writes there reach the GPU by
     the submit's existing flush.
1. **Elements from a plan.** Pure code in `src\chipsets\intel`, host
   tests against every declaration type the core plans, checked against
   `v9x_d3d_ps9_wide_vertex`'s values, defaults included.
2. **The ring.** Pure allocator with the hold-until-sequence rule, host
   tests for wrap, a full ring and a draw larger than a quarter of it.
3. **The entry.** `v9x_d3d_hsw_draw_shader9_fetch`: the state, samplers,
   kernel and constants of `v9x_d3d_hsw_draw_shader9`, split out and
   shared as GCN's `ps9_prepare` was; the scan; the copy; one indexed
   3DPRIMITIVE. Refusals counted by reason. HD 4600 only.
4. **ps_1_1 through the 2.0 builder on Haswell.** It follows from the
   entry, so before the entry is published: `hsw_ps20.c` over the whole
   1.1 corpus in the EU model, against the 1.1 path, as `vi_ps20.c` was.
5. **Measure** on the 4570: V9XD9's rows (its indexed, strip and fan
   draws among them), V9XD32, 3DMark03 with grabs against today's frames,
   and V9XPROF again with the same grouping. Check VCPERIOD after each
   reset. Scores recorded, not compared. Then decide on a GPU depth cut
   and clip, from the refusal counts.

## Not in scope

- **Fixed-function and DirectX 7/8 draws.** They use the TL path, whose
  indexed pieces are already drawn as such.
- **Hardware vertex processing.** After this, and only if the runtime's
  share has grown enough to matter.
- **Several draws to a batch**
  ([intel-haswell-multi-draw-batches.md](intel-haswell-multi-draw-batches.md)).
  It attacks the setup per batch; this one attacks the number of batches
  and what the CPU writes into them. They add.
- **Ivy Bridge and Sandy Bridge.** They have no PS 2.0 path (parked).

## Decision: the arena (Michael, 2026-12-22)

Where the ring lives. Step 0 drew from all three kinds of memory alike.
Chosen for this feature alone, DirectDraw's heap looked cheapest. Chosen
for what is to come on this chip, it is not.

**What later work wants from the same place:**

| Work | Needs |
|---|---|
| this plan | vertices and indices, a few MiB, written once and read once |
| several draws to a batch | larger state, batch and vertex areas |
| vertex shaders | up to 256 constants a draw, pulled from memory |
| the runtime's own buffers in place (as on the Carrizo) | tens of MiB that live for many frames |
| DX7, DX8, OpenGL, Glide | the same ring, from any process |

**What the machine has.** The 4570's stolen memory is 32 MiB. DirectDraw's
heap ends at 1EA0000h (30.6 MiB), of which 1024x768x32 surfaces with
depth take about 12. The texture pool is 32 MiB of system RAM the mini-VDD
allocates at boot and maps through the GTT, at 32-64 MiB of the aperture.
On this chip stolen memory and RAM are the same DRAM.

**Recommended: an engine arena at the top of the pool.** The last 4 MiB of
the pool's 32 are kept from DirectDraw's heap 1 and belong to the driver.

- It costs no video memory, and 4 MiB of about 60 for textures.
- No mini-VDD change: those pages are already allocated and mapped, and
  step 0 fetched vertices and indices from the last of them.
- It lives as long as the boot and belongs to no process, so nothing is
  freed when a program dies, and DX8, OpenGL and Glide can use it.
- It has one interface, an offset and a size. When the runtime's buffers
  are to live in place, the pool and the aperture mapping grow behind it
  and the users do not change.
- With no pool, or a small one, there is no arena and draws go today's
  way. It keeps an eighth of a pool of 32 MiB and nothing of a smaller
  one.

To build it: the 16-bit side stamps a pool smaller by the arena, and the
HAL finds the arena above it, as the Carrizo's buffer span is found above
its heap. Not measured: the engine reading state, constants or batches
from pool pages. Only vertices, indices and textures have been.

**Not chosen:**

- *DirectDraw's heap, while a DX9 context exists.* Takes scarce video
  memory from the program that needs it most, belongs to one process, and
  its lifetime has to survive crashes and mode changes. Each later feature
  would repeat that work.
- *A larger engine reserve.* Permanent and simple, but video memory again,
  and the mini-VDD's constants and mapping change each time it grows.

**Further on: cached pages.** Haswell's GPU shares the CPU's last-level
cache, so pages mapped as cacheable would let the CPU read what it wrote at
full speed and need no aperture. That removes the slow CPU reads the
Carrizo pays for buffers in video memory. The pool was deliberately mapped
uncached ([plan](intel-haswell-system-memory-textures.md), decision 2);
it needs its own measurement before the runtime's buffers move in.

## Risks

- **The gain is not known.** 38.7 % is what the work costs, not what the
  change returns. On the t630 the same step barely moved 3DMark03 until
  other per-draw costs were cut
  ([record](../decisions/2026-12-21-gcn-hwvp-step3-fetch-wired.md)).
- **An indexed draw can count as drawn and draw nothing.** GCN's did, for
  a missing high address, while V9XD9's list rows passed. Step 5's rows
  must include indexed draws and strips, checked by pixel.
- **ps_1_1 changes builder** for every DX9 title on Haswell, not only
  those that gain from it.
