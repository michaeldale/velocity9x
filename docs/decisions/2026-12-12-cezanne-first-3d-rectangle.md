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

## Phase 3, step 1: Gouraud (boot 161)

The HAL of 20035ba6's code (TL VS with GFX9 FLAT, `1ecc2063`) installed
by WININIT rename and the agent's `reboot` (boot 160 to 161), V9XDDP
run, unattended by a script that waited for the machine. Capture:
[`../probe/cezanne-gfx9-3d-phase3-2026-12-12/`](../probe/cezanne-gfx9-3d-phase3-2026-12-12/).

- The rectangle again: DRAW-OK.
- Carrizo's /gouraud check, two triangles of TL vertices over a 64x16
  target, **GOURAUD-OK** on the first run: every one of 1024 pixels
  within 2 of the ramp (row 0: FF028040h at x 0, FFFD8040h at x 63),
  green 80h, blue 40h, alpha FFh. Fence in 21 polls, no GFXHUB fault.

So on GFX9 the TL VS's FLAT loads fetch vertices from carve-out MC
addresses with SADDR off, and the Gouraud PS's VINTRP, VOP3
`v_cvt_pkrtz_f16_f32` and compressed FP16 export work as encoded for
GCN 3. Next: a textured draw (the stream builder takes a linear 2D
texture since `20035ba6`), then depth.

## Phase 3, step 2: texture (boot 200, 2026-12-18)

Carrizo's /texture check as a third once-a-session draw after Gouraud
(`v9x_s15_draw_texture`, branch `cezanne-outstanding`): a 64x16 A8R8G8B8
texture, GFX9 linear (tile index 0, SW_MODE 0), texel n = 7E57AB1Eh +
n x 9E3779B9h, mapped 1:1 with point sampling onto a third 64x16 target
through vi_shader.c's texture PS. Only V9XHAL.DLL replaced (WININIT
rename, hash matched), agent `reboot` (199 to 200), V9XDDP run. Capture:
[`../probe/cezanne-gfx9-3d-phase3-texture-2026-12-18/`](../probe/cezanne-gfx9-3d-phase3-texture-2026-12-18/).

- DRAW-OK and GOURAUD-OK as before.
- **TEXTURE-OK** on the first run: all 1024 pixels equal to their texel,
  byte for byte. Fence in 9 polls, no GFXHUB fault.

So the GFX9 image descriptor with VI's field positions and SW_MODE 0, the
sampler descriptor, and `image_sample` as encoded for GCN 3 read a linear
texture from carve-out MC addresses correctly. Not covered: bilinear,
16 bpp texture formats, mipmaps (still refused on GFX9). Next: depth.

## Phase 3, step 3: a linear depth buffer (boots 201-202, 2026-12-18)

The plan's open question: whether GFX9's DB takes a linear (SW_MODE 0)
depth surface, which Linux and Mesa never give it. `v9x_vi_3d_depth`
gained GC 9's DB layout (DB_DEPTH_SIZE X_MAX/Y_MAX, DB_Z_INFO FORMAT and
SW_MODE 0, the bases with their _HI halves, DB_Z_INFO2/STENCIL_INFO2
EPITCH = pitch - 1; host-tested), refused unless `depth_linear`. The HAL
runs Carrizo's /zlinear check after texture: Z cleared to 1.0, then red
over the 64x16 target at 0.5, green over the left half at 0.75, blue over
the right half at 0.25, LESS with writes; Z16, then Z24 in 32-bit cells.
Captures: [`../probe/cezanne-gfx9-3d-phase3-depth-2026-12-18/`](../probe/cezanne-gfx9-3d-phase3-depth-2026-12-18/).

- No hang, no GFXHUB fault, fences in 22 polls, CP still running.
- Colour exact for both: red left, blue right, no green. The depth test
  and writes happen.
- The buffer is not rows of the pitch. Boot 202 mapped a cleared 16 KiB
  from the base: **Z16** wrote 0.5/0.25 (8000h/4000h) into the first
  128 bytes only, the first row's worth, and nothing else; **Z24** wrote
  a row's worth (256 bytes, 800000h/400000h) at every 512 bytes for 8
  rows (offsets 0, 512, .. 3584) and nothing after.

So the DB keeps 16 rows' depths in one row's space (Z16) or in 8 rows
spaced twice the pitch apart (Z24): rows alias. The colour result is
right only because every row of this draw has the same depth, which
hides the aliasing. A linear Z buffer is not usable on GFX9, as Mesa
assumes. The plan's Decision 2 is now due: port Mesa addrlib's GFX9 Z
swizzle equations, or ship without a CPU-lockable Z buffer. Not tried:
other EPITCH or DB_DEPTH_SIZE values with SW_MODE 0.

## Phase 1's open cases (boots 200 and 202, 2026-12-18)

- DOS box: the owner opened a full-screen MS-DOS Prompt, ran DIR and
  EXIT (boot 200, the agent does not drive DOS on this machine); the next
  V9XDDP's scratch check answered C0DE0003, CP-RUNNING, read pointer equal
  to write pointer.
- A longer run: boot 202, the CP left running by the first DirectDraw
  start at about 12:14 UTC, the owner using the PC (DxDiag's DirectDraw
  test among it); V9XDDP at 31 minutes' uptime: check 6, C0DE0006 in 2
  polls, CP-RUNNING, GRBM idle.

Captures: [`../probe/cezanne-gfx9-3d-phase1-dosbox-2026-12-18/`](../probe/cezanne-gfx9-3d-phase1-dosbox-2026-12-18/).
Phase 1's gate is met for these cases; the read-pointer reset on a
second ring setup in one boot is still unneeded and untried.

## Phase 3, step 4: SW_4KB_Z depth (boot 206, 2026-12-19)

Decision 2 taken as "port addrlib" (`93ac8475`): GFX9 depth is now
SW_MODE 4 (SW_4KB_Z, 4 KiB Z-order blocks, no pipe or bank XOR), sized
and addressed by `gfx9_zorder.c`. The check replaced: Z cleared to 1.0,
a red plane over the 64x16 target with z = n / 256 at element n =
2x + 8y + 5 (0 to 0.5 left to right and top to bottom), then a blue
rectangle at 0.5, LESS with writes. Expected: red where n < 128, blue
elsewhere; every depth element, read through the equation, within
tolerance of min(n / 256, 0.5); rows 16-31 of the aligned surface still
cleared; the rest of a 16 KiB span at 4F000h still FFFFFFFFh. Z16, then
Z24 in 32-bit cells. Only V9XHAL.DLL replaced (WININIT rename, hash
matched, staged file gone), agent `reboot` (205 to 206), V9XDDP run.
Captures: [`../probe/cezanne-gfx9-3d-phase3-zorder-2026-12-19/`](../probe/cezanne-gfx9-3d-phase3-zorder-2026-12-19/).

- PSP load status 0 for all images, CP-RAN then CP-RUNNING; DRAW-OK,
  GOURAUD-OK, TEXTURE-OK as before.
- **Z16 DEPTH-OK**: pitch 64, aligned height 32, 4096 bytes. Corners
  0500h (x0 y0, 5/256), 7D00h (x0 y15, 125/256), 8000h (x63 y0, held at
  0.5 by the blue rectangle). WorstError 0, ColourBad 0, DepthBad 0,
  OutsideBad 0. The colour grid shows the diagonal edge where n = 128.
- **Z24 DEPTH-OK**: 8192 bytes, corners 050000h, 7D0000h, 800000h,
  WorstError 0 and every count 0.
- No GFXHUB fault, fences in 21-22 polls.

So the DB addresses a SW_4KB_Z surface exactly as addrlib's equation
says, for 2 and 4-byte elements, and the boot-202 aliasing was the
linear mode, not the register setup. Every element was exact, not just
within tolerance. Z24's 64-wide target spans two 32x32 blocks, so the
step from one block to the next along a row is covered; Z16's fits in
one 64x32 block. Not covered: more than one row of blocks (the
block-row stride, pitch / block width blocks per row), stencil, compressed depth (HTILE), and a CPU write read back by
the DB. Phase 3 is done; next is Phase 5's D3D HAL, whose Z locks use the
same equation.
