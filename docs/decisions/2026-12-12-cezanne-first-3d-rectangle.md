# The Cezanne's first 3D rectangle: GFX9 needs CB_MRT0_EPITCH

Date: 2026-12-12. Machine: M-VEYK4N (Ryzen 9 5900HX, Cezanne `1002:1638`,
GC 9.3, ReBIOS, Windows 98 SE), remote help. Plan:
[ati-cezanne-gfx9-3d.md](../plans/ati-cezanne-gfx9-3d.md) Phase 2.
Captures: [`../probe/cezanne-gfx9-3d-phase2-2026-12-12/`](../probe/cezanne-gfx9-3d-phase2-2026-12-12/).

## What was built

- `vi_3d.c` gains a `gfx9` flag on its PM4 stream, as it has `gfx6`,
  switching only what GC 9 changes for a solid rectangle, from Linux
  v6.12's `gc_9_0_offset.h`, `gc_9_0_sh_mask.h`, `soc15d.h` and
  `gfx_v9_0.c`:
  - ACQUIRE_MEM (58h) for the shader-cache sync, with SURFACE_SYNC's
    CP_COHER_CNTL bits (28C40000h) and a SIZE_HI of FFFFFFh;
  - RELEASE_MEM (49h) for the fence: TC_WB, TCL1, TC, TC_MD,
    CACHE_FLUSH_AND_INV_TS_EVENT, EVENT_INDEX 5 (00238514h), DATA_SEL 1;
  - the GFX9 colour block: BASE, BASE_EXT, ATTRIB2 (MIP0 height and
    width less one), VIEW, INFO, ATTRIB (SW_LINEAR, RESOURCE_TYPE 2D);
  - DB_Z_INFO at A00Eh, not VI's A010h;
  - VGT_SHADER_STAGES_EN MAX_PRIMGRP_IN_WAVE 2, radeonsi's GFX9 value;
  - CB_MRT0_EPITCH (A1E8h), the pitch less one (added after boot 158).
- The solid VS and PS are VI's (`vi_shader.c`), unchanged: VOP1, VOP2,
  export and `s_endpgm` keep their GCN 3 encodings on Vega by Linux's and
  LLVM's tables. Not checked word by word against AMD's Vega ISA guide;
  Phase 4 does that.
- `eng_soc15.c`, once a session after the ring test leaves the CP
  running: the shaders, a fence and a 64x16 32 bpp target in the window
  (filled with 5A5A5A5Ah, and the 48 rows after it), the stream appended
  at the CP's write pointer, the fence polled, every pixel read back into
  `V9XS15DR.TXT` with a map of the target. Claims nothing.

Host tests: `test_solid_rect_gfx9` failed first against the unchanged
builder (20 checks), then passed; its EPITCH check failed first too (2
checks). The VI and GFX6 streams' tests did not change. `run-checks.ps1`
passed for 0fe9e55f.

## What was measured

V9XHAL.DLL alone installed by WININIT rename, then the agent's `reboot`,
then V9XDDP for the session's first DirectDraw start.

| Boot | Build | Fence | Result |
|---|---|---|---|
| 157 | 0fe9e55f | landed, 18 polls, no fault, GRBM idle | DRAW-WRONG: 32 red pixels outside, none inside |
| 158 | + the target map | the same | DRAW-WRONG: row 0 red at x 8-39; rows 4-11 untouched; nothing past the target |
| 159 | + CB_MRT0_EPITCH 63 | the same | **DRAW-OK**: rows 4-11, x 8-39 all FF0000FFh (256), the other 768 the fill |

The colour (FF0000FFh, R in the low byte) and the x range were right
from the first run; only the rows were wrong. With EPITCH at the clear
state's 0 every row of the rectangle landed on row 0. radeonsi writes
`CB_MRT0_EPITCH` with the surface's pitch less one on GFX9; Carrizo's
GFX8 stream has no such register.

The ring test and the CP check before the draw behaved as at boot 156
(CP-RAN, left running, scratch checks answering).

## What this shows, and does not

- The GFX9 shader engines fetch the shaders, and the CB writes the
  target, at carve-out MC addresses under the GFXHUB VMID 0 setup the
  ring test uses: one of the plan's unknowns answered.
- VI's solid shaders run on Vega as encoded.
- Only a solid rectangle in a linear 32 bpp target. Gouraud, texture,
  16 bpp and depth (and whether the DB takes a linear Z surface) are
  Phase 3.
- The draw ran once, at the first DirectDraw start of each of three
  boots; it is not run again in a session.
