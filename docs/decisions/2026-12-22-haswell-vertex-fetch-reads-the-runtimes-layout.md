# HD 4600: the vertex fetch reads the runtime's vertices exactly

Date: 2026-12-22

Status: **measured on one machine.** The i5-4570 (HD 4600, 8086:0412),
boot 569, a HAL-only swap from the measurement branch
`hsw-in-place-probe` (local, never merged) over main `aea721d8`'s set.
Evidence: [`../probe/haswell-in-place-vertices-2026-12-22/`](../probe/haswell-in-place-vertices-2026-12-22/).
Step 0 of [the in-place plan](../plans/haswell-dx9-vertices-in-place.md).

## Method

At the first DirectX 9 shader draw the HAL drew one quad under a
one-instruction ps_2_0 by today's path (wide vertices, three a triangle),
read it back, then drew it again from the runtime's own form: XYZRHW,
diffuse, specular and one texture coordinate pair, 32 bytes a vertex,
four vertices and 16-bit indices. The 48 x 48 region around it was
compared pixel by pixel. The quad has fractional edges and a different
rhw, colour, coordinate and fog at each corner. The half-pixel offset was
added to x and y while the vertices were copied. The target was 5:6:5, so
a difference too small to change a 5- or 6-bit channel would not show.

## Result

| Row | Vertices in | What it fetches | Pixels differing |
|---|---|---|---:|
| v0, v1 | the slot | D3DCOLOR as B8G8R8A8_UNORM | 0, 0 |
| t0 | the slot | two floats, z 0 and w 1.0 by component control | 0 |
| fog | the slot | the specular's alpha alone, R8_UNORM at byte 23 | 0 |
| no diffuse | the slot | (1, 1, 1, 1) by component control | 0 |
| strip | the slot | the same quad as a four-index strip | 0 |
| v0, fog | the heap | | 0, 0 |
| v0, fog | the texture pool | | 0, 0 |
| **control**: v0 fetched from v1's bytes | the slot | | **1,433 of 1,433 drawn** |

V9XD9 passes 158 rows on the same boot.

## What this settles

- The vertex fetch fills the whole wide record from the runtime's layout,
  defaults and fog included, with the vertex stage off.
- Indexed lists and strips draw through it.
- The CPU's writes to heap and to pool memory reach the fetch through the
  submit's existing flush.
- **The half pixel needs nothing from the pipeline.** The plan asked for a
  viewport or pixel-location route because vertices "no longer pass
  through the CPU". They do: its own design scans x and y while copying,
  so the copy writes them back moved.

## Not settled

- FLOAT1, FLOAT3 and FLOAT4 elements, more than one coordinate set, and
  declaration layouts with a FOG element: step 1's tests, then V9XD9.
- A vertex buffer larger than a slot, or one still being read when it is
  written again: step 2.
- Speed. Nothing here was timed.
