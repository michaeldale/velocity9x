# Intel Gen3: vertices from a buffer, indices and cull on the chip

Status: step 0 passed on the netbook 2026-12-22
([record](../decisions/2026-12-22-gen3-vertex-fetch-indices-and-cull-work.md));
steps 1-5 done the same day on the netbook
([record](../decisions/2026-12-22-gen3-vertex-buffer-draws-on-the-netbook.md));
step 6 the same day
([record](../decisions/2026-12-22-gen3-dx9-draws-from-the-vertex-buffer.md));
step 7 done for the GMA 900 on 2026-12-23
([record](../decisions/2026-12-23-gma900-vertex-buffer-draws.md)); the GMA 3100
and 3150 machines were offline. The four proposals at the end of the file were
accepted the same day. Claims about the tree cite `b00ffe03`.

Machine: the netbook (945GSE / GMA 950, Atom N280). The GMA 900, 3100 and
3150 share the engine and take the change with it.

## Why

The HD 4600 and the Carrizo gained by copying each vertex once and letting
the GPU fetch it
([HD 4600](haswell-dx9-vertices-in-place.md),
[GCN](ati-gcn-hardware-vertex-processing.md)). Gen3 has no vertex shader,
but it has a vertex fetch, which this driver does not use.

Today every Gen3 triangle goes down the ring inline:

1. the core expands indices, so a vertex shared by six triangles is
   converted and sent six times;
2. the core culls each triangle on the CPU;
3. the engine tests each corner against the guard band, copies it to side
   arrays, copies it again into the stream with its float checks, and the
   decoder reads the stream once more;
4. at most 64 triangles make a batch (`V9X_I9XX_RUNTIME_MAX_TRIANGLES`),
   each with the whole state block, a flush and a completion marker.

What it costs, from the netbook's 3DMark 2001 SE profile
([record](../decisions/2026-12-13-netbook-hal-ox.md), one run, 361 s,
`VSync=2`):

| Share of the main thread | |
|---|---:|
| V9XHAL.DLL | 55.5 % |
| of which vertex and triangle work (`d3d_dp2`, `d3d_core`, `r3d_records`, `r3d_clip`, `i9xx_float`, `_vertex`, `_multitex`, `_3d_decode`) | about 30 % |
| of which `d3d_i9xx`, mostly waiting for the ring | about 17 % |

The two shares inside the HAL are estimates from its sample counts by
object. `d3d_dp2` and `d3d_core` also hold per-draw work, so 30 % is a
ceiling on what this plan addresses, not a predicted gain. Where the GPU
is the limit, nothing here helps: 3DMark03's Game Test 3 drew at about
0.5 fps.

## What the chip offers

From Mesa's gallium i915 driver, read 2026-12-22 (`i915_prim_vbuf.c`,
`i915_state_immediate.c`, `i915_state.c`, `i915_reg.h`). Intel published
no Gen3 3D reference, so none of this is Intel's word, and step 0
measured each point below on the netbook.

- **Vertex buffer.** S0 holds its address, S1 the vertex width (bits
  24-29) and pitch (bits 16-21). Mesa sets both to the vertex size in
  dwords. They load with the same packet as S2-S6.
- **Indexed draw.** `3DPRIMITIVE` with `PRIM_INDIRECT` and
  `PRIM_INDIRECT_ELTS`, then 16-bit indices inline, two to a dword, first
  in the low half. Mesa sends at most 1,188 a primitive, which its batch
  buffer sets, not a stated hardware limit.
- **Sequential draw.** `PRIM_INDIRECT_SEQUENTIAL` and one dword with the
  first vertex.
- **Cull.** S4 bits 13-14: BOTH 0, NONE 1, CW 2, CCW 3. BOTH is zero, so
  an unset field would discard everything.

The [2026-10-25 record](../decisions/2026-10-25-intel-indexed-draws-and-hardware-cull.md)
turned an indexed path down because "no reference driver" used
`PRIM_INDIRECT_ELTS`. That is wrong: `i915_vbuf_render_draw_elements`
does. Its other reason, the guard band, was measured and shipped in
November.

**The layout already fits.** Gen3's fixed attribute order is position
(x, y, z, rhw), primary colour, secondary colour, coordinates. That is a
`V9X_R3D_VERTEX` as it stands: 8 dwords, one coordinate pair. A two-unit
draw adds its second pair: 10 dwords.

## What is already there

- **The core half.** `draw_indexed`, with `indexed_pool_vertices` and
  `indexed_two_units`: the core converts only the vertices the indices
  name, once each, and rebases the indices (`v9x_d3d_dp2_compact`).
  Haswell and GCN use it. An engine that answers -1 gets the list path
  as before.
- **Larger lists.** `batch_triangles`, up to 512.
- **The guard band,** 1,024 pixels, and its per-vertex test.
- **An arena's shape.** Haswell keeps the last 4 MiB of a full 32 MiB
  texture pool from DirectDraw, and the HAL infers it from the published
  size, so the shared record did not change.
- **Completion markers.** Each batch stores a sequence number that the CPU
  can read without touching the ring.

## Design

- **Arena.** The end of a full 32 MiB pool, by Haswell's rule. A machine
  with a smaller pool or none keeps today's inline path; nothing is taken
  from it. The pool is written through the aperture, as textures are.
- **Allocator.** Gen3 can have many batches outstanding, unlike Haswell's
  two slots, so this is a ring of regions, each held until its batch's
  sequence is stored. When it is full, wait for the oldest. When the
  status page is not proven, there is no sequence to wait on, so the
  inline path is used.
- **One pass over the vertices.** The copy into the arena applies today's
  rules: band, z in [0, 1] with the edge step, rhw positive and finite,
  a non-finite coordinate as 0, specular alpha forced to 1 when it is not
  a fog factor. A vertex that breaks a rule the list path would clip or
  refuse sends the call back with -1, before anything is submitted.
- **Memory safety.** The decoder still reads the stream before the ring
  gets it. It must also accept S0, S1, an S4 cull value and the two
  indirect primitives, and only when:
  - S0 to S0 + vertices x pitch lies in this batch's region;
  - every index is below the vertex count;
  - the cull is the one value the limits name, never BOTH.

  The vertices are not in the stream, so the decoder cannot check their
  positions. The copy pass does. This is weaker than today, where a
  second reader checks every x and y; the read-back from write-combined
  memory that would restore it is too slow. **Decision 2.**
- **Flat shading** is declined, as on Haswell: the list path copies the
  provoking vertex's colours, which a shared vertex cannot take.
- **Size.** At most 1,188 indices a primitive, a multiple of three. Larger
  calls go in pieces, indices only: the vertices are copied once for the
  call, which Haswell's slots could not do.
- **Flush.** Whether the vertex cache needs invalidating when the arena is
  reused is not documented to us. S0 bit 0 disables an automatic
  invalidate in Mesa's header, so it is left clear, and step 0 tests reuse
  of the same address.

## Steps

0. **Done 2026-12-22: every question answered yes** (record above).
   1,536 indices in one primitive draw too, so a 512-triangle call need
   not be split. As planned: **questions first,** on the netbook, on a measurement branch, each with
   a pixel readback and a control that must differ. Read the 945
   specification update for vertex-buffer errata before the first run.
   - sequential and indexed draws from the pool at 8 and 10 dwords match
     the inline draw, exactly;
   - each S4 cull value against both windings;
   - the same arena address rewritten between two draws draws the new
     vertices;
   - 1,188 indices, and an index near 65,535;
   - the profile above again, on current main and with vsync on, with
     statics resolved. If vertex work is not a large share then, stop and
     say so.

   Stop rule: a hang or fatal exception ends the series until understood.
   Restart with `reset`; it has blue-screened here
   ([record](../issues/2026-11-14-netbook-fatal-exception-0e-at-agent-reset.md)),
   so Michael may need to power-cycle.
1. **Packets and decoder,** host tests first: S0/S1/S4, both primitives,
   and a refusal for each rule under Memory safety. The scenes and inline
   builders stay as they are. 16-bit builds must not grow: `I9XXCODE` is
   nearly full.
2. **Arena and allocator,** host tests: wrap, a full ring, a region not
   freed early, a sequence that wraps, pools of 32, 16, 8 and 0 MiB.
3. **`draw_indexed` and the hardware cull,** one and two units, fog,
   specular, stencil and 32 bpp through the state code the list path uses,
   split out and shared. Refusals counted by reason.
4. **Lists too.** Non-indexed runs go in as a sequential draw and
   `batch_triangles` rises to 512. These are still culled in the core, so
   S4 says NONE.
5. **Measure,** once 1-4 are complete:
   - V9XD32 at DDI 5, 6 and 7 (T9 and T11 are the cull and indexed rows),
     V9XDDP, V9XGLP, V9XD9;
   - 3DMark 2001 SE and Half-Life with frames looked at, refusal counts
     and the profile again. Scores recorded, not compared.

   Then decide whether calls with a few vertices past the band should be
   split rather than sent back.
6. **DirectX 9 shader draws.** `draw_shader9_fetch` for Gen3. Gen3's order
   is fixed, so the copy re-lays the runtime's vertex from the core's plan
   instead of describing it to the chip. At most 4 + 2 + 32 dwords, within
   S1's 63. Setting this entry also moves ps_1_1 programs of a DirectX 9
   context to the 2.0 builder, so `i9xx_ps20.c` runs the whole 1.1 test
   set in the model first.
7. **The other machines.** GMA 900, G31 and GMA 3150, one record each,
   where one is reachable and its pool is 32 MiB.

Steps 1-4 are one piece of work and land before any game is measured.

## Risks

- The indexed mode may misbehave on this chip in a way Mesa's use does not
  show. Step 0 is there for that; step 4 needs only the sequential form,
  which is a fallback worth having alone.
- The gain may be small: Half-Life's batches are small records
  ([record](../decisions/2026-09-30-halflife-batches-are-small-records-not-culling.md)),
  which neither indices nor larger batches change.
- Copying to write-combined memory, then sending indices, may cost more
  than inline for very small draws. If step 5 shows it, a minimum size.

## Not in scope

- Vertex shaders or hardware T&L: Gen3 has neither.
- Keeping the application's own buffers on the GPU between draws. DirectX
  7 and 8 vertices reach us already transformed, new each frame.
- Several draws to a batch, or skipping repeated state
  ([batch cost](intel-gen3-batch-cost.md), stopped by its own rule).
- Pixel shader gaps (fog after a 2.0 shader, volume textures).
- Gen4, which has its own engine.

## Decisions (Michael)

All four taken as proposed, 2026-12-22.

1. **Arena size.** Proposed: 1 MiB. That is 32,768 one-unit vertices, and
   it leaves 31 MiB for textures. The HD 4600 took 4 of 32.
2. **The position check.** Proposed: the copy pass alone checks vertex
   positions, as Haswell's does. The November measurement found no write
   outside the drawing rectangle at any distance to 3,968 pixels, so that
   rectangle, which the decoder still checks, is the second guard.
3. **External symbols.** The packet builders and the allocator would be
   new `v9x_i9xx_` functions shared between files, which CLAUDE.md asks to
   agree first. Proposed: yes, in two new files, `i9xx_vbuf.c` (packets)
   and `i9xx_arena.c` (allocator).
4. **Order.** Proposed: DirectX 7 and 8 (steps 1-5) before DirectX 9
   (step 6), since those are the games this machine can run.
