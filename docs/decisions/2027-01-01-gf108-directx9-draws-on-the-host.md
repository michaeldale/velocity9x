# GeForce GT 630 (GF108): DirectX 9's draws, on the host

Date: 2027-01-01. No card: M-WR8B90 is offline. Slice 2 of
[the plan](../plans/nvidia-gf108-directx9.md); its gate is met. **Nothing here has run on
the chip, and the driver does not offer it.**

## Decided: built, not offered

`d3d_gf108.c` has two engine tables. The one the driver uses is DirectX 7 and 8's, as on
the card since 2026-12-31. The other has DirectX 9 as the RTX 3080 does, less pixel shaders
3.0. `V9X_D3D_GF108_DX9` says which is which; slice 3 sets it to 1, and the other table
goes once the card has drawn. Both are compiled in every build, so neither rots.

## What it took

Less than the plan thought. The blocks left out of `d3d_ga102.c` came in unchanged: the
program table, sixteen samplers, the draw under a shader, the chip's own vertices, mip
chains that come as their top alone, queries. Volumes, sRGB, float formats and textures
by number were already in the GT 630's own halves and had no test.

New is where queries are answered: 32 KiB in the region behind the page tables, and the
engine's answer to whether a submission is done. A number the running channel has not
given out counts as done: it is an earlier channel's, its count is lost, and a program that
asks until it gets one would never stop.

The RTX 3080's drawing module is the same code, by disassembly.

## Checked

| Check | Result |
|---|---|
| Every method and value of the new draws, clears, float targets and queries against NVIDIA's `cl9097.h` | 401 different pairs, all in a named field with a listed value |
| A wide draw and a fetched one with everything turned on | 225 of 256 words, 412 of 512 |
| Texture headers: volume, sRGB, six float formats | as `cl9097tex.h` numbers them |
| `gf108_engine_test.c`, the query memory among copies, draws and a restart | pass |
| `gf108_draw9_test.c`, below | pass |

The script that holds values to the header is the one that found one of Phase 5's two
faults. It first complained 75 times here, each time wrongly: it took every array of
methods to have 32 entries.

### Whole draws

Until now nothing ran `d3d_gf108.c` on this machine. `tools/diag/gf108_draw9_test.c` does,
with DirectX 9 on, before a channel that is only memory. It reads back what was submitted
as the chip would: programs where the methods say, constants as bound, each texture by the
number the program fetches, vertices by their attributes. Then it runs both programs in the
model and compares with the shaders' arithmetic done apart.

It draws with one, two, three and sixteen textures; two vertex streams with indices, and
none, two, three and six clip planes, once with fog; two queries, one inside the other; and after a channel
restart. A 3.0 shader is refused and counted.

15 faults put into the wiring are all seen. One, the clip planes' row, was not until a draw
had fog as well: without fog or points the planes and the wrong row are the same. Of two in
the query memory one is seen and one does not compile.

Both tests run by `build-gf108-channel-probe.ps1 -EngineTest`, which the gate does not call.

## Not shown

- The chip: whether it takes any of this. cl9097.h says a value exists, not that it is
  right; one of Phase 5's faults was a limit the header does not give.
- Cube maps, volumes, mip chains, float targets, depth, blending and points in whole draws
  here: the words they make are tested, their way through `d3d_gf108.c` is not.
- The core's side: which caps the 9.0c runtime is told. V9XD9 asks that on the card.
- Speed, and whether 58 MiB for DirectDraw is enough for a game.
