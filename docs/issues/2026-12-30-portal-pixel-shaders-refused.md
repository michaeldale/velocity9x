# Models missing in Portal and Episode Two: their pixel shaders were refused

Date: 2026-12-30. Machine: M-Y594FB, GeForce RTX 3080 (`10DE:2216`), boots 100
to 113. **Status: fixed, in code every card shares; the games were run on the RTX
3080, the tests on the HD 4600 and t630 too.**

## Seen

The owner reported glitches left in Portal at DirectX level 90. In the menu's
glass room only the bed's shadow was there. The round door, the door frame and
the light strips were missing too
([picture with them](../probe/source-games-2026-12-30/portal-menu-bed-boot109.png)).
This was so in every frame grabbed here since boot 100, and the
[record of that day's first fix](2026-12-30-rtx3080-portal-directx-9-far-too-bright.md)
called the menu right. The draw log had marked those draws `LOST`.

## Three causes

All 692 pixel shaders Portal makes for its menu, and 2,031 with Episode Two's,
were captured and put through the parser and each card's compiler on the host.

1. **Registers r12 and up.** 66 of the 692 name up to r15 and are marked 2.0,
   which has 12. Cards with pixel shaders 3.0 claim 32 (`PS20Caps.NumTemps`), and
   the runtime passes such a shader on. Our parser refused it, and the GCN,
   TeraScale and HD 4600 compilers would have. All take r0 to r31 now.
2. **Outputs oC1 to oC3.** 69 write them. One render target is claimed, so they go
   nowhere, but every compiler refused the shader. Those writes are taken out as
   the shader is kept (`v9x_d3d_ps9_one_target`).
3. **More than 1,024 shaders.** Episode Two names 1,301. The table has 4,096 slots
   now and three times the room, and is searched from the handle's own place.

| Compiler | Refused before | After |
|---|---|---|
| RTX 3080, of Portal's 692 | 135 | 0 |
| GCN, TeraScale | not counted | 0 |
| HD 4600 | not counted | 66 |

The HD 4600 has twelve blocks for registers and refuses a shader that needs more
at once. It refused these before as well.

## Not known

- No game was run on a card other than the RTX 3080.
- Whether the HD 4600's 66 could fit: a register first written in part is held
  from the shader's start, which may be more than is needed.
