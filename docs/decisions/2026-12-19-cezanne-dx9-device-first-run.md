# Cezanne DX9 device: two stages, stencil and pixel shaders pass; DDI 8's hang was SI-rewritten shaders

Date: 2026-12-19. Phase 5b slices a and b of
[`../plans/ati-cezanne-gfx9-3d.md`](../plans/ati-cezanne-gfx9-3d.md) on
M-VEYK4N. Captures:
[`../probe/cezanne-gfx9-d3d-phase5b-2026-12-19/`](../probe/cezanne-gfx9-d3d-phase5b-2026-12-19/),
reports fetched with `get` (complete), except where a file says otherwise.

## Boot 213: HAL of cc6a6063 (slices a and b), 16-bit side unchanged

V9XD32 at 32 and 16 bpp, against boot 211:

- T12 (two stages) **PASS**, was skipped; T13's two-unit run **PASS**.
  The GFX9 MUBUF TL2 vertex shader reads both streams through strided
  V#s correctly, so GFX9's buffer_load_dwordx4 (17h) and the SI V# words
  work on this card.
- T24 (stencil) runs: `T24ZCreateHr=0`, the D24S8 is created. Cases A, C
  and D right; B wrong: its depth-only clear returned `80070057`
  (invalid parameters), so the depth stayed at the earlier draw's 0.5
  (BInside 40h, CellA 800000h against the Oland's FFFFFFh).
- T19 `SKIP-NO-PS`: no pixel shader without DDI 8.
- Everything else as boot 211; no engine timeouts.

Cause of B: `eng_vi.c` sends every Z-buffer fill, and a D24S8's masked
(depth-only or stencil-only) fill through `fill_masked`, to the CP's
`v9x_d3d_vi_depth_fill`; `eng_soc15.c` had neither, so a masked fill was
declined and a part fill of a SW_4KB_Z buffer would have gone to SDMA as
rows of bytes, the wrong samples. Fixed: `eng_soc15.c` routes Z-buffer
fills to the CP depth fill, SDMA only for a whole Z buffer without
stencil over every byte of its blocks, and gains `fill_masked`.

## Boot 214: the fix, and DDI 8 stamped

The full package with the fill routing and `CAP_D3D_DDI8` stamped by
`cezanne_engine16.c` (as the Oland's), so programs get pixel shaders.

- V9XD32 at 32 bpp: T24 **PASS** (`T24ZOnlyClearHr=0`, A-D right), T12,
  T13, T14, T15, T16, T21 PASS. T19 ran pixel shader 1.1
  (`T19PixelShaderVersion=FFFF0101`) and **drew nothing**: every pixel
  inside the shader rectangle kept the background (A5A6A5h), none drawn
  outside. `Failures=1` (T19).
- V9XD32 `/bpp16` then **froze the machine** at its mode set to 16 bpp
  (the report ends at `Stage=2-exclusive-setmode`; the owner: "System
  freezes"). The owner restarted it; boots 215 and 216 followed.
- Boot 216, the same build: V9XD9 (DDI 9) read every test FAIL, its first
  plain `Draw` included (Inside and Outside FF000000h). `V9XTRACE.INI`:
  fault `56493344h`, `vi_cp.c`'s V9X_VI_CP_FAULT_DRAIN, build
  `cc6a6063-dirty`, `EngineIdleTimeouts=1`: a batch's fence never landed,
  and the CP was given up.

So every DDI 8 and 9 draw, each of which goes through a built pixel
shader (`vi_ps11.c`/`vi_ps20.c`) and the wide or wide9 vertex shader,
stopped the CP on GFX9, while DDI 6's draws, the GFX9 TL2 MUBUF VS among
them, ran right. Which part (the built pixel shaders' words or state on
GFX9, the wide VS, the PS table and its descriptors) is not known; the
freeze at the next mode set followed a hung CP and is not explained
further. DDI 8 is taken back out (`cezanne_engine16.c`), the rest kept.

## Boot 217: DDI 8 out again

Only V9XDISP.DRV replaced (no `CAP_D3D_DDI8`); the HAL is boot 214's
(staged hash 9F9A7FDD..., the fill routing in it). A rebuild of the same
HAL sources hashes differently (F0F8D4CC...), for a reason not looked
into, so the installed file is named by its hash.

V9XD32 at 32 and 16 bpp: **`Failures=0`, `Result=PASS`**, T24 (stencil)
PASS with the depth-only clear (`T24ZOnlyClearHr=0`), T12 and T13's
two-unit run PASS, T19 `SKIP-NO-PS`, `RunDdi=6`, no idle or FIFO
timeouts, and the machine stayed up through both mode sets.

Left on the owner's machine: this set, `Direct3D=0`. Next: draw the
GFX9 pixel shader path on its own in a once-a-session check (the wide VS
with a fixed PS, then a built PS) to find which part stops the CP,
before DDI 8 is stamped again.

## Boot 218: the pieces drawn on their own

Three once-a-session draws after the depth checks (`eng_soc15.c`'s
`v9x_s15_draw_isolation`), each a white 64x16 rectangle read back
(capture `V9XS15DR-boot218-isolation.TXT`):

| Check | VS | PS | Result |
|---|---|---|---|
| CezanneWideVs | GFX9 MUBUF wide, strided V# | vi_shader.c's colour PS | OK, 21 polls |
| CezannePs20 | the FLAT TL VS | vi_ps20.c's `mov oC0, v0` (32 words, 127 VGPRs, 8 SGPRs), zeroed table | OK, 8 polls |
| CezanneWide9Ps20 | GFX9 MUBUF wide9 | the same program | OK, 23 polls |

So neither the wide VSs nor a vi_ps20.c program, built as the host tests
run it, stops the CP.

## Boot 219: the hung batch

DDI 8 stamped again for one run (a scratch build), and `vi_cp.c`'s
quarantine on the Cezanne now writes its batch history (no VI register
reads) to `V9XCZCP.TXT`. The two files' hashes were not checked at this
boot (the check script took its file list as one string and compared
nothing); that the scratch driver ran shows only in DDI 8's behaviour
and the fault trace's build, `8bb3c28e-dirty`. V9XD9 alone (windowed, no mode set): `Draw` and
`Scissor` PASS, then from `Ps20C31Green`, the first program reading a
constant, every test FAIL; fault 56493344h again; the machine froze
and the owner restarted it (boot 220).

The batch whose fence (26Ah) never landed (`V9XCZCP-boot219.TXT`): the
wide9 VS from its slot, the PS at the arena, its table address in two
user SGPRs. The PS's words were not GCN 3's: SOP1 `s_mov_b64` as op 04h
(SI; GCN 3's is 01h), `s_wqm_b64` 0Ah, VOP3 with the D2h prefix and EXP
with F8h, both SI's. `d3d_vi.c` rewrote every vi_ps11.c and vi_ps20.c
program into SI words (`v9x_si_shader_from_vi`) unconditionally, those
paths having run on the Oland alone; GFX9 then ran SI encodings as other
instructions. The isolation draws loaded the words as built, which is
why they passed. That the hang began with a constant read and not with
`Draw`'s fixed-function program is not explained by this; both were
rewritten.

Fix: the rewrite only on GFX6 (`v9x_d3d_vi_gfx6()`), at both sites.

## Boot 221: the fix, DDI 8 stamped

V9XDISP.DRV and V9XHAL.DLL of the fix, both hash-matched.

- V9XD9 (DDI 9): 129 PASS, 12 FAIL, 9 SKIP, no hang. Failing:
  `Sampler9PsBorder`, `Sampler9FfBorder`, `Sampler9PsSplitUV`,
  `Sampler9FfSplitUV`, `Size9FfWide13Lod0/7/12`, `TexAlpha9Decal`, and
  their summaries. The Oland's 2026-12-07 V9XD9 passed every one of those
  it has (TexAlpha9 is newer than it). Border colours are refused on GFX9
  (`vi_3d.c`); the split-U/V and 13-wide mip cases are not looked into.
- V9XD32 at 32 and 16 bpp: **`Failures=0`, `Result=PASS`**, T19 PASS
  (pixel shader 1.1: push, four textures, kill, bem, fog, specular,
  lines; cube skipped, not claimed), T24 and T12 PASS, no timeouts; the
  16 bpp mode set that froze at boot 214 ran.

Left on the owner's machine: this set with DDI 8, `Direct3D=0`.

## Boots 222-223: border colours and split U/V

V9XD9's Sampler9 border and split-U/V rows (the split case has a border
on one axis) drew nothing: `vi_3d.c` refused a GFX9 draw with a border
table. GFX9's TA_BC_BASE_ADDR is VI's context register (Linux
gc_9_0_offset.h 0020h) with a `_HI` at 0021h for bits 47:40, which our
40-bit addresses leave 0, and the S#'s BORDER_COLOR_PTR and _TYPE are
where VI has them (Mesa gfx9.json); the refusal went.

Boot 222: the fixed-function rows passed (border FF206098, FF2060A0 at
this 16 bpp desktop); the pixel shader rows read FF986020, red for blue.
GFX9 passes the border colour through DST_SEL, VI does not; `d3d_vi.c`
writes each table entry in the order the shader reads, so the shader
path's X-Z swapping selects swapped it back. GFX9's T# word 4 has
BC_SWIZZLE (31:29) for this, set from the format's swizzle by Mesa's
`ac_border_color_swizzle`: ZYXW (4) for the swapping selects now (host
test watched failing first).

Boot 223: V9XD9 **134 PASS, 7 FAIL** (Sampler9 all PASS; left:
`TexAlpha9Decal` and `Size9FfWide13Lod0/7/12` with their summaries);
V9XD32 `Result=PASS` at 32 and 16 bpp, no timeouts.

## Boot 224: the 13-wide chain's mips

V9XD9's Size9 Wide13 (4096 x 4, 13 levels, LOD bias 0, 7 and 12)
passed through a pixel shader and drew nothing through fixed function.
The map and the GFX9 post-pass take it (host test). `vi_3d.c`'s TL draw
refused any texture whose pitch is below its width; on GFX9 a linear
chain's pitch field holds its rows (epitch), 17 here against a width of
4096. The pixel shader path builds its T# without that check. The check
now skips a GFX9 chain (`texture_gfx9` with levels; host test watched
failing first). V9XD32's T21 passed before only because its chain's
rows exceed its width.

Boot 224: V9XD9 **138 PASS, 3 FAIL** (Size9 all PASS, the fixed-function
levels FF000000, FF700000, FFB80000, C0 at 16 bpp; left `TexAlpha9Decal`
with its summaries); V9XD32 `Result=PASS` at 32 and 16 bpp.

## Boot 227: the decal stage

TexAlpha9Decal (stage 0 SELECTARG2 DIFFUSE for colour, SELECTARG1
TEXTURE for alpha, blended over the base) read FF00FC00 on boot 224,
the vertex's solid green. The GFX9 limits did not claim
`color_input`, so the core bound no texture for a stage whose colour
leaves it out, and the quad blended at the vertex's alpha (FFh). The
map now takes the core's `V9X_R3D_COLOROP_INPUT` into a built PS op,
`V9X_VI_PS_INPUT`: the diffuse kept, its alpha the texel's
(`v_mov_b32 v11, v7`) or the product (`v_mul_f32 v11, v7, v11`). The
GFX9 limits claim it (host tests watched failing first). The VI limits
(Oland and the other GCN chips) still do not; nothing has been run
there.

The card was at boot 227, not 225: the agent was offline for about 11
minutes before the deploy went through, and the machine restarted twice
more before the HAL hash was checked (match). V9XD9 **141 PASS, 0
FAIL**; TexAlpha9Decal FF308860 as expected. V9XD32 `Result=PASS` at 32
and 16 bpp.

## Boots 229-230: cubes, volumes, indexed draws, DXT, anisotropy

The rest of Phase 5b (commits c0459905, 6d5b0e7a, d6c8b79d): cubes and
volumes in addrlib's linear layers, indexed draws by VGT_INDEX_TYPE,
DXT in a port of addrlib's SW_4KB_S with each chain placed whole
(`gfx9_standard.c`), DXT cubes as a thin array of that chain, and
anisotropy no longer dropped. The agent was offline about an hour
before boot 229.

Boot 229 (V9XHAL.DLL B55A67976C438F78, hash-matched):
- V9XD9 **158 PASS, 0 FAIL**, Volume9 (slices, level 1, L16) and
  Sampler9 Ps/FfAniso among them.
- V9XD32 at 32 and 16 bpp: every T19 DXT row passes (Dxt1/3/5 through a
  pixel shader and fixed function, mismatches 0). The SW_4KB_S port
  matches the sampler.
- T19 **Cube fails**: 911 of 1053 inside pixels. The test's cube is
  8 x 8 A8R8G8B8, two levels, red naming the face, green and blue the
  column and row. Placed as addrlib's linear padding has it (each face
  holding its chain, 12 rows of 256 bytes, faces 3072 bytes apart).
  The first and last bad pixels decode exactly if the sampler finds
  level 0's faces 2048 bytes apart, one level-0 face. First bad: wanted
  face 5 row 4.9, got face 3 row 0.9 of level 1 = byte 10240 + 4.9
  rows. Last bad: wanted face 4 row 5.9 column 1, got face 3 row 1.9
  column 1 = byte 8192 + 5.9 rows. Rows within a face were right, so
  the 256-byte row pitch stands. Volumes keep addrlib's slice-major
  layout, which Volume9's slice and level-1 rows passed. The deviation
  is the 2D array's alone.
- Hypothesis killed: a linear GFX9 cube with levels is laid out as
  addrlib's ComputeSurfaceLinearPadding says. Not measured: where the
  sampler looks for a linear array's level 1. T19 draws the cube
  magnified, so it samples level 0 only.

Fix (this boot's commit): a linear cube on GFX9 is placed level-major
(`v9x_d3d_vi_gfx9_cube_layout`), level 0's faces one face apart as
measured, and sampled at level 0 alone (MAX_MIP 0); its other levels
are placed for the runtime. DXT cubes keep addrlib's tiled array, which
no test here reaches.

Boot 230 (F119A238C16E97CF, hash-matched): V9XD9 **158 PASS, 0 FAIL**;
V9XD32 `Result=PASS` at 32 and 16 bpp, T19 Cube 0 mismatches (largest
channel error 8).

Owner, after boot 227 (chat 1360): "No changes on gta sa and settler
iv", so the decal and mip fixes did not change those two games. After
boot 230 (chat, 2026-12-19 09:39-09:42 UTC): GTA SA starts clean,
shows the NVIDIA logo and the title screen, then crashes (the spray
animation after the logo is missing); Settlers IV unchanged.

Boot 231: the whole ati set from 99ed2910 (all six files hash-matched;
the boot 230 set kept off the machine). V9XD9 158 PASS, 0 FAIL; V9XD32
`Result=PASS` at 32 bpp. Until here four of the six files were older
builds (the DRV from a946cc4c, the others from before this branch's
DX9 work).

Boot 245 (2026-12-20): the whole ati set from 40d92b92, the merge of
carrizo-dx9 (the t630's Carrizo DirectX 9 work), all six files
hash-matched, built by a passing run-checks.ps1
([reports](../probe/cezanne-merge-carrizo-2026-12-20/)):
- V9XDDP: COMPLETE.
- V9XD9 (rebuilt with the merge's format rows): 158 PASS, 0 FAIL. The
  new rows show DXT1/3/5 textures and cubes available and DXT volumes
  refused (D3DERR_NOTAVAILABLE).
- V9XD32: Result=PASS, 34 PASS and 0 FAIL at both 32 and 16 bpp.
The merge left the Cezanne's results as they were.

## Owner reports (chat, 2026-12-19, on the boot 211-217 builds)

Need for Speed: Porsche "works the first time with this configuration",
with "a few artefacts in the corner"; Settlers IV shows "many black
artefacts on mouse movements"; 256 colours cannot be selected (ReBIOS
lists no 8 bpp mode); DirectX 9 did not work (no DDI 9 in those builds;
dxdiag showed DDI 6 on boot 217's); Settlers IV is "extremly slow",
which the owner thinks is behind its artefacts. Direct3D 8, Glide,
OpenGL and 3DCIF not yet tried by the owner.
