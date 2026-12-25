# DirectX 9 with pixel shader 3.0 on the R3E (Mullins, GCN 2)

Date: 2026-12-26

Status: **measured on one chip**, `1002:9854` in M-JJN1ZZ (AMD GX-412HC,
remote help), boots 71-74, the working tree on `2cfd4b5f` (builds named
dirty). `1002:9850` (GitHub issue 86) shares the code and has not run it.
Evidence: [`../probe/m-jjn1zz-mullins-dx9-2026-12-25/`](../probe/m-jjn1zz-mullins-dx9-2026-12-25/).
Steps 1 to 3 of [the plan](../plans/ati-mullins-dx9.md).

## What was built

The chip takes the R7 250's shader words and the Carrizo's packets and
registers. In one build: two texture stages, pixel shaders to 3.0, indexed
draws, DXT, stencil, cubes, volumes, L16, alpha targets, DDI 8 and 9, and
a 128 MiB heap instead of 16. The CPU processes the vertices.

One thing is GCN 2's own. A strided buffer's `NUM_RECORDS` counts vertices
there, as on GCN 1, and bytes only on GCN 3. The shared code took every
chip that was not GFX6 or GFX9 for GFX8; the stream now says GFX7.

## Results

| Test | R3E | R7 250 (4570) | Carrizo (t630) |
|---|---|---|---|
| V9XD32, 32 and 16 bpp | PASS | PASS | PASS |
| V9XD9 | 158 PASS, 0 FAIL | 158, 0 | 158, 0 |
| 3DMark 2001 SE, 1024x768x32 | completes, 2155 (boot 71), 2540 (boot 74) | completes | completes |
| 3DMark03 | completes, 237 | not run on this build | not run on this build |

The two 3DMark 2001 SE scores are recorded, not compared: the first run
also wrote ten frames to disk.

Frames seen and right: the car chase, Dragothic, Lobby, Nature, a shader
test and DOT3 bump mapping from 3DMark 2001 SE; Game Tests 1 and 2 of
3DMark03. Game Tests 3 and 4 ran and were not seen.

## The first clear of a new device was refused now and then

On the R3E alone, 9 of 22,884 clears in one 3DMark 2001 SE run and 8 of
19,026 in the next were refused. The two local machines refused none.

What the evidence ruled out, in order:

- **The rectangle.** Every refusal was the whole 1024x768 surface, target
  and depth buffer the same size.
- **The frame grabs.** Boot 73 ran without them and refused 8.
- **The clear, the vertex arena, the graphics CP.** None of the marks in
  the fill path fired.

**Cause: the DMA engine did not start.** It is started again at every mode
set, and a fence is run through it. 21 of those starts on boot 73 timed out
with the engine out of its halt, the ring on, `RPTR` 0 and no fence
written. A failed start turns the engine off for that one call; the next
call starts it again, and that worked. The depth buffer has no CPU fill, so
a clear that met a failed start was refused. A start that failed elsewhere
cost only the timeout.

**Fix:** the engine goes through SRBM's soft reset before each start. The
old code set the halt bit and loaded the microcode over an engine still
running from the mode before. Linux radeon resets this block at every stop,
and amdgpu before a restart; our Evergreen start already did it.

| Build | Clears | Refused | Failed starts |
|---|---|---|---|
| before, boot 73 | 24,051 | 8 | 21 |
| with the reset, boot 74 | 23,950 | 0 | 0 |

A start that fails now writes `V9XVIDMA.TXT` once a boot, and the first 32
refused clears of a boot are named in `V9XD7.LOG`. Before this neither left
a trace.

Mullins alone is reset. The Carrizo starts its engine the same way, but no
failure has been seen on the t630: no refused clear, and no
`V9XVIDMA.TXT` after a release-probe and V9XD9 session on the build that
writes one.

## Not known

- Why the halt alone was enough most of the time.
- Whether the 9850 behaves the same.
- Whether this is behind the flicker in issue 86. Nothing here says so.
