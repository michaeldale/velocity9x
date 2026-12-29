# GMA 950: large white areas in 3DMark03's Game Tests 2 and 3

Opened 2026-12-22. Machine: the netbook (GMA 950, 945GSE), Windows 98 SE,
3DMark03 at 1024 x 576 x 32.
Evidence:
[`../probe/gen3-dx9-vertex-buffers-netbook-2026-12-22/`](../probe/gen3-dx9-vertex-buffers-netbook-2026-12-22/),
`3dmark03-frames-boot495.png`, `-boot497.png` and `-boot498.png`.

**Closed 2026-12-29**, fixed in two parts: DirectX 9's states
([record](../decisions/2026-12-29-gen3-dx9-states.md)) and the registers of
1.x shaders ([record](../decisions/2026-12-29-gen3-has-three-u-registers.md)).
Complete frames of Game Tests 2, 3 and 4 look right.

## Seen

- Screenshots of Game Test 2 (Battle of Proxycon) and Game Test 3 (Troll's
  Lair) show much of the scene flat white, other parts black or dark, and a
  few surfaces textured. One Game Test 2 frame has flat grey instead.
- Game Test 1 looks right.
- It is there with DirectX 9 draws from the CPU's vertices (boot 495) and
  from the vertex buffer (boots 497, 498), so the vertex path is not the
  cause.
- The record of 2026-12-07 called Game Test 1 "mostly white and dark grey".
  Game Test 1 no longer looks so; whether that was this fault is not known.

## 2026-12-29: the white is gone

With DirectX 9's blending, biases, sampler and volumes claimed
([record](../decisions/2026-12-29-gen3-dx9-states.md)), Game Test 2 draws
coloured light and shadow where it drew flat white, in five screenshots, and
Game Test 3 light through a window on shelves and floor, in one
([`frames`](../probe/gen3-3dmark03-merged-2026-12-29/)). Which of the four
does it was not tried.

Fixed the same day: the missing texture detail was a register the part does
not have ([record](../decisions/2026-12-29-gen3-has-three-u-registers.md)).
As first written: most surfaces show no texture detail, and one Game Test 3
screenshot has a white patch behind a door. Most of the Game Test 2 ones carry
3DMark's status bar, so they are probably finished frames. The machine then
stopped
([issue](2026-12-29-gen3-3dmark03-game-test-3-stop.md)).

## Not known

- Which pass draws the white. Both tests light a scene in several passes
  with stencil shadows; Game Test 1 does not.
- Whether the frame is white when complete. A screenshot can fall between
  passes, and a frame takes seconds here.

## Counters worth a look

`D3dTextureRefusedBounds=606` and `I9xxDrawsRefused=626` on boot 496 (613
refused on 498), over the whole run. They were not tied to a test.
