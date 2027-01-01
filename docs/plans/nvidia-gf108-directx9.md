# GeForce GT 630 (GF108): DirectX 9

Date: 2027-01-01. Status: **slices 0 to 4 are done: DirectX 9 with shaders 2.0 runs on the card**
([pixels](../decisions/2027-01-01-gf108-pixel-shaders-2-on-the-card.md),
[vertices and the rest](../decisions/2027-01-01-gf108-directx9-vertices-queries-and-floats.md)); slices 1 and 2 on the host
([shaders](../decisions/2027-01-01-gf108-pixel-shaders-2-on-the-host.md),
[draws](../decisions/2027-01-01-gf108-directx9-draws-on-the-host.md)). The rest runs on
M-5F8HGW, the same PC (M-WR8B90) after its
owner's reinstall, online since 2027-01-01 with DirectX 9.0c.

Follows [nvidia-gf108-gt630.md](nvidia-gf108-gt630.md), which is done and left DirectX 9
out because the PC had the 8.1 runtime.

## Recommendation

Do pixel shaders 2.0 first, with vertex shaders 2.0, and stop there for a decision.
Pixel shaders 3.0 are a second project on this chip, and the reason is registers.

## What is there

The GT 630's Direct3D is the RTX 3080's source compiled a second time
(`include/velocity9x/gf108_d3d.h`). The RTX 3080 has DirectX 9 whole. So the work is what
`V9X_GA102_AS_GF108` leaves out, and what the older chip does differently.

| Piece | RTX 3080 | GT 630 today | To do |
|---|---|---|---|
| Vertex shaders 1.1, 2.0 and the fixed function | `ga102_ps20.c` | the same, through `gf108_vs.c`; 3DMark 2001 SE runs on it | let DirectX 9's draws use it |
| Pixel shaders 1.x | `ga102_ps11.c` | the same, drawn | none |
| Pixel shaders 2.0 | `ga102_ps20.c` | not offered | slice 1 |
| Pixel shaders 3.0 | `ga102_ps20.c` | not offered | slice 6, if wanted |
| Draws under a shader, 16 samplers, wide vertex | `d3d_ga102.c`, about 200 lines left out | none | slice 2 |
| DirectX 9's own vertex draws | 43 lines left out | none | slice 2 |
| Mip chains that come as their top alone | 29 lines left out | none | slice 2 |
| Occlusion and event queries | 45 lines left out | none | slice 2 |
| Texture headers | its own layout | the older layout, no volumes checked | slice 2 |

The instruction encoder has 22 of the 30 functions the translator calls. Missing: `any`,
`branch`, `label`, `target`, `neighbour`, `difference`, `tex_gradients` and `constants`. The
first seven serve 3.0 alone: its branches, `dsx` and `dsy`, `texldd` (read from their
callers, and the RTX 3080's [record](../decisions/2026-12-30-ga102-pixel-shaders-3.md)).
`constants` serves vertex programs, where `gf108_vs.c` already puts
`v9x_gf108_sh_indexed` in its place.

## The registers

The translator gives each register of a shader four of the chip's, and counts on 253. This
chip has 63.

- **2.0 should fit.** It has 12 temporaries, so 48 registers at the worst, which leaves 15
  for a fetch's coordinates and result and for sources. Inputs can be interpolated where
  they are read, and constants are read in place. This is arithmetic, not a measurement.
- **3.0 may not.** It has 32 temporaries, 128 registers at the worst, and branches.

`gf108_vs.c` already solves this for vertex programs: it writes down what the translator
asks, leaves out what nothing reads, and gives a value a register only while it is needed.
Two things are new for pixels:

1. **Groups.** A fetch reads and writes registers side by side. Vertex programs never
   needed that.
2. **Kills and derivatives.** A lookup's level comes from its neighbours, so a fetch must
   not move past a kill, nor be dropped for a pixel that is out.

## Slices

Each ends in a gate. A gate that fails stops the plan there and is written up in
`docs/decisions/`.

### 0. The card as it comes back

**Done 2027-01-01, gate met: 3DMark 2001 SE 5588**
([record](../decisions/2027-01-01-gf108-baseline-under-directx-90c.md)): the PC is M-5F8HGW now.

No driver change of ours in it. Needs the owner's word that DirectX 9.0c is installed;
they install it, not we. `V9XD9` cannot run without it.

- The machine's new ID, the driver and boot, the runtime's version.
- Today's GitLab main installed. The build posted on GitHub 88 has not run on a GT 630, and
  the dithering claim is newer still.
- V9XD32 at 16 and 32 bits, V9XGLP, V9XGLIDP, and one 3DMark 2001 SE run. 5651 was the
  score with the 8.1 runtime. The 9.0c runtime is a different path into the driver for
  DirectX 8 programs too, so this is the number later slices are held to.

Gate: all as on boot 65.

### 1. Pixel shaders 2.0, on the host

**Done 2027-01-01, gate met**
([record](../decisions/2027-01-01-gf108-pixel-shaders-2-on-the-host.md)): all 3,359
programs taken and right, 32 registers at most, 60 in the worst case made for it. A 1.x
shader's depth was in the wrong register; fixed, to be looked at in slice 3.

- The writing-down encoder of `gf108_vs.c` made to serve both kinds of program, with groups.
- `test_ga102_ps20.c`'s programs through it, in the model that `gf108_sh_sim.c` is.

Gate: every 2.0 and 1.x program the RTX 3080 takes is taken here and matches the reference
interpreter, and the most registers any of them needs is written in the record. One
refused for registers is a failure here: a refused vertex program goes to the processor, a
refused pixel program draws nothing. If some do not fit, decide between local memory for
the overflow and leaving those out, with the count in hand.

### 2. The DirectX 9 draws, on the host

**Done 2027-01-01, gate met**
([record](../decisions/2027-01-01-gf108-directx9-draws-on-the-host.md)): built and not
offered. Whole draws run on the host with both programs in the model.

- The blocks left out of `d3d_ga102.c` and `ga102_d3d.c`, on this chip's terms: textures
  and samplers bound by number, sixteen of them; constant buffers in whole 256 bytes.
- Volume and mipmapped headers in the older layout.
- Every method and every value they send looked up in `cl9097.h` by script, as Phase 5 did.
  That found one of two faults then. The other, a limit the header does not give, cost a
  boot.
- `gf108_engine_test.c` with the new draws and with queries.

Gate: run-checks green; the RTX 3080's objects the same as before, by disassembly.

### 3. On the card: pixel shaders 2.0

**Done 2027-01-01, gate met**
([record](../decisions/2027-01-01-gf108-pixel-shaders-2-on-the-card.md)): one fault, four textures a stage.

Set `V9X_D3D_GF108_DX9` to 1 in `d3d_gf108.c`; for this boot, take `draw_shader9_vs`,
`query_mark` and the float formats out of its table. Claim 2.0 with blends, depth bias, samplers, sizes, stencil, volumes and points
(`V9X_D3D_DX9_*` less PS30). Vertices on the processor for this boot, so that a fault has
one place to be.

Gate: V9XD9 passes but for what is not claimed, a depth written by a 1.x and a 2.0 program
among it; V9XD32 as in slice 0.

### 4. On the card: vertices, clip planes, float formats, queries

**Done 2027-01-01, gate met**
([record](../decisions/2027-01-01-gf108-directx9-vertices-queries-and-floats.md)): no fault found.

Set `V9X_D3D_GF108_DX9` to 2. The fetch must read every type `DeclTypes` claims (HwvsTypes
rows). One at a time within as few boots as the faults allow. V9XD9 `/hwvs`, its Technique9 and
FloatRt9 rows, its query row.

Gate: V9XD9 and `/hwvs` pass; 3DMark 2001 SE within a few percent of slice 0, or the cause
found.

### 5. Programs

- 3DMark03 if the owner has it or agrees to it, with frames looked at.
- One DirectX 9 game of the owner's, ideally one they can compare with another card.
- Memory: DirectDraw's heap is 58 MiB and the RTX 3080 went to 112 before Half-Life 2 was
  smooth. BAR1 is 128 MiB at most on this card; 64 are mapped, and one place at 96 MiB was
  [found to be video memory](../decisions/2026-12-31-gf108-copy-engine.md). Enlarging the
  heap is its own change, made only if a game runs out.

Gate: a game looks right to its owner.

**Stop here and decide on 3.0.**

### 6. Pixel shaders 3.0, if wanted

- The seven missing instructions. The RTX 3080's way of branching needs no barriers, only
  writes held back and a vote, which suits this chip as well if it has the vote; check
  first.
- Registers kept through loops: one pass back is not enough, the lists must be worked out
  until they stop changing.
- Somewhere for what does not fit 63.
- Claimed only when V9XD9's Sm3 rows pass and the count of refused programs is known. A
  game told 3.0 may choose shaders it would not have at 2.0, so a partial claim is worse
  than none.

## Risks

- **Speed is not known.** In 3DMark 2001 SE this card scores 5651 and the RTX 3080 13,108,
  in different PCs. F.E.A.R. runs at 1.3 frames a second in one scene on the RTX 3080, for
  a cause not known, and that would follow us here if it is in the shared code.
- **It is an owner's PC over a relay.** A stopped card needs them at the machine. Several
  checks a boot, and `reset`, not `reboot`. Its Wi-Fi slows after an hour or so.
- **Two encoders agreeing is not the chip agreeing** (the RTX 3080's boot 97). Each new form
  of instruction counts only once it has run on the card.
- **The 9.0c runtime refuses what the caps do not say**, before the driver is asked
  ([F.E.A.R.](../issues/2027-01-01-fear-black-rooms.md)). The claims of slice 3 are to be
  complete, not modest.
- The shared sources: a change for this chip can break the RTX 3080. Its objects are
  compared at each slice, and V9XD9 run there when they differ.

## Needed from Michael

1. Nothing for slices 1 and 2.
2. For slice 0, a word to the owner about DirectX 9.0c, on GitHub 88 or in chat.
3. After slice 5, yes or no to 3.0.

## Not planned

Vertex shaders 3.0 (the runtime's on the RTX 3080 too), multiple render targets,
antialiasing, compressed tiles, the memory clock.
