# Direct3D on AMD Cezanne (GC 9.3, GFX9)

Date: 2026-12-07. Status: decision 1 taken (Michael, 2026-12-12: 3D
now). Phase 0's probe built 2026-12-12, not run: `V9XRNAU` reads 23 more
GC registers (listed in `renoir_audio_probe.asm`, "Direct3D Phase 0"),
each offset checked by computation against Linux v6.12's
`gc_9_0_offset.h`. Run it twice in one boot: before any DirectDraw
program (ReBIOS's state), then after one (the HAL's PSP load, golden
settings and CP ring test have run).

Phase 0, after DirectDraw, measured on M-VEYK4N boot 154 (2026-12-12,
build 99e5e74d-dirty installed; V9XDDP run first). Capture:
[`../probe/cezanne-gfx9-3d-phase0-2026-12-12/`](../probe/cezanne-gfx9-3d-phase0-2026-12-12/).
Fields decoded with Linux's `gc_9_0_sh_mask.h`:

- GB_ADDR_CONFIG `24000042`: NUM_PIPES 2 (four), NUM_SHADER_ENGINES 0
  (one), NUM_RB_PER_SE 1 (two), MAX_COMPRESSED_FRAGS 1, ROW_SIZE 2.
  The same as `_READ`.
- CC_RB_BACKEND_DISABLE and GC_USER_RB_BACKEND_DISABLE `0`: both RBs on.
- CC_GC_SHADER_ARRAY_CONFIG `FF000000`: INACTIVE_CUS FF00h, so CUs 0-7
  of SE0/SH0 (GRBM_GFX_INDEX `0`, not broadcast). GC_USER_* `0`.
  RLC_LB_ALWAYS_ACTIVE_CU_MASK `1`, RLC_PG_ALWAYS_ON_CU_MASK `3`,
  SPI_PG_ENABLE_STATIC_CU_MASK `FF`.
- CC_GC_PRIM_CONFIG `0E020000`: INACTIVE_IA 2, INACTIVE_VGT_PA Eh.
- PA_SC_RASTER_CONFIG `4A00126A`, `_1` `4C`: already programmed; by
  whom is state A's question.
- SQ_CONFIG `01180000`, SPI_CONFIG_CNTL `0062C688`, DB_DEBUG `0`,
  SQ_UTCL1_STATUS `0`.
- The CP after the ring test: CE, PFP and ME halted (CP_ME_CNTL
  `15000000`), both MECs halted (`50000000`), RB0 read and write pointers
  `400`, SCRATCH_REG0 `DEADBEEF`, GRBM_STATUS `3028` (idle, DB/CB clean).
  GRBM_STATUS_SE1-3 read `6` like SE0 on a one-SE part.

The first run refused offset 163C0h: the VxD's window count was a
literal (178) that the added windows outgrew. Fixed to count the table.

State A, before any DirectDraw program: boot 155 (the owner restarted;
SCRATCH_REG0 `0` shows the HAL had not run). Against state B:

| Register | Before (ReBIOS) | After the HAL's setup |
|---|---|---|
| GB_ADDR_CONFIG | `24000011` (NUM_PIPES 1 = two, PIPE_INTERLEAVE_SIZE 2 = 1 KiB) | `24000042` (four pipes, 256 B), Linux's Renoir golden value |
| PA_SC_RASTER_CONFIG, `_1` | `4A00126A`, `4C` | the same: set before Windows, not by us |
| SPI_PG_ENABLE_STATIC_CU_MASK | `FFFF` | `FF` |
| RLC_CNTL | `0` | `1` |
| RLC_CGCG_CGLS_CTRL | `1003C` | `0` (coarse clock gating off) |
| GC_VM_L2_CNTL, GC_VM_CONTEXT0_CNTL | `80602`, `7FFE80` | `80603`, `7FFE01` (GFXHUB VMID 0 on) |
| CP_ME_CNTL, CP_MEC_CNTL | `15000000`, `50000000` | the same: halted before and after |

Unchanged: RB and CU layout, SQ_CONFIG, SPI_CONFIG_CNTL, DB_DEBUG, the FB
location and system aperture. Phase 0's gate is met: the values are
recorded, and the layout (one SE, two RBs, eight CUs, four pipes) is what
setup_rb and constants_init need in Phase 2.

Phase 1, the CP left running: built `819c6d5c`, installed on M-VEYK4N
by WININIT rename over the 99e5e74d-dirty set (six files hash-matched,
package c58d9b01-dirty = 819c6d5c's code), boot 156 by the agent's
`reboot`, which came back on its own. Capture:
[`../probe/cezanne-gfx9-3d-phase1-2026-12-12/`](../probe/cezanne-gfx9-3d-phase1-2026-12-12/).

- The ring test as before (CP-RAN, read pointer 400h), then
  `Left=running`.
- Five later checks across three V9XDDP runs and two live mode switches
  (V9XMSW to 800x600x16 and back to 1024x768x16): each answered
  C0DE0001-C0DE0005 within 2 polls, the read pointer equal to the write
  pointer (403h to 40Fh), CP_ME_CNTL 0 (nothing halted), GRBM_STATUS
  3028 (idle).
- V9XDDP `Result=COMPLETE` on every run, as on the old set.

Gate partly met: the scratch tests pass after mode switches and across
programs; the DOS box case and a run of more than a few minutes are
not done. The read-pointer reset is not needed while the CP stays up.

Phase 3 step 1, Gouraud: **done at boot 161** (2026-12-12, GOURAUD-OK first run; [record](../decisions/2026-12-12-cezanne-first-3d-rectangle.md)). Textures next, then depth.

Phase 3 step 2, a linear A8R8G8B8 texture, point-sampled: **done at boot 200** (2026-12-18, TEXTURE-OK first run, every pixel exact; same record). Depth next.

Phase 3 step 3, linear depth: **measured at boots 201-202** (2026-12-18, same record). The DB tests and writes depth on a SW_MODE 0 surface without a fault, but does not address it as rows of the pitch (Z16 keeps every row in the first row's 128 bytes; Z24 eight rows 512 bytes apart). A linear Z buffer is not usable; **Decision 2 below is due** before depth continues.

**Decision 2 taken (Michael, 2026-12-19): port addrlib's GFX9 Z equations.** Done in source the same day: `gfx9_zorder.c` is addrlib's SW_4KB_Z equation (swizzle mode 4, the smallest Z-order mode addrlib allows for depth, no pipe or bank XOR, so independent of GB_ADDR_CONFIG); its host test checks every element of a multi-block surface at 1, 2, 4 and 8-byte elements against a port of addrlib's other route (Morton generation in HwlComputeSurfaceAddrFromCoordTiled). `vi_3d.c` gives GFX9 depth SW_MODE 4 unless `depth_linear`; the HAL's depth check draws a sloped plane crossed by a flat rectangle at 0.5 and reads every element back through the equation, with the rest of a 16 KiB cleared span required untouched. **Measured at boot 206** (2026-12-19, record `2026-12-12-cezanne-first-3d-rectangle.md`): DEPTH-OK for Z16 and Z24, every element exact through the equation, nothing written outside the surface. Phase 3 is done. CPU locks of a Z buffer (Phase 5) use the same equation.

Phase 4, the GFX9 shader words: **done in source** (2026-12-19, [record](../decisions/2026-12-19-gfx9-shader-words.md)). Checked against Mesa's aco opcode table and LLVM's GFX9 assembler tests: every word is GCN 3's but `v_movrels_b32`, which GFX9 dropped. ps_3_0's `v#[aL]` uses GPR index mode on GFX9; the host model runs GFX9's rules for it. Not run on the card (needs Phase 5).

Phase 5, mapped 2026-12-19 (code read, nothing built). `d3d_vi.c` is
mostly engine-neutral, but every engine call goes to `vi_cp.c`, which
refuses a non-VI engine (`v9x_vi_cp_mapped`) and whose `start` runs the
whole VI bring-up. Its fixed window offsets (fence and shaders at
14000h/15000h, ring at 100000h) land on the Cezanne's SDMA ring and
firmware staging; the Cezanne's window is free from 200000h. In order:

1. A CP submit adapter in `eng_soc15.c` over the running CP: ring room
   checked against the read-pointer writeback, a fence and shader slots
   (the GFX9 TL VS) and the vertex arena from 200000h, GFX9's HDP flush,
   and invalidate before a fence read. `vi_cp.c`'s entry points dispatch
   to it by engine type.
2. Ordering against SDMA: drain the CP before SDMA work and in
   `wait_idle` and the heap flip; settle SDMA before a CP batch.
3. `d3d_vi.c`: `stream->gfx9` on `ATI_SOC15`.
4. `d3d_vi_map.c`: GFX9 textures at tile index 0, one level (vi_3d.c's
   GFX9 refusals); render targets and textures at 256-byte rows until
   other pitches are measured (only 256 has run on the card).
5. `d3d_select.c`: `ATI_SOC15` to the VI device on `CAP_D3D`; then
   `cezanne_engine16.c` stamps `CAP_D3D`.
6. Before depth: Z surfaces on SW_4KB_Z blocks and Z locks through
   `gfx9_zorder.c` in place of the 1D detile (`d3d_vi.c`'s
   `tiled_depth`/`convert_depth`).

Steps 1-3 **done in source** 2026-12-19 (Michael approved the exported
`v9x_soc15_cp_*` API): `vi_cp.c` has a SOC15 mode that adds its batches,
fences (RELEASE_MEM at window 60100h, HDP invalidated before each read),
groups, vertex arena (200000h) and shader slots (61000h, the GFX9 TL VS)
over eng_soc15.c's running CP and touches no VI register; the ring stays
the ring test's 8 KiB (D3D batches are 512 dwords), with a room check
against the written-back read pointer. eng_soc15.c drains the CP before
SDMA work, in its idle wait, the heap flip and the scratch check.
Dormant until step 5 stamps `CAP_D3D`; built, not run. The write pointer
has never passed the ring's end on the card (it reached 79Fh); D3D will
be the first to wrap it, Linux's counting-on GFX9 way.

Steps 4-6 **done in source** 2026-12-19, not run:
- `d3d_vi_map.c`'s `v9x_d3d_vi_map_gfx9`, a post-pass after every map:
  textures sampled linear at level 0 with anisotropy off; BC, cube and
  volume refused; depth height on the SW_4KB_Z block, its pitch on it or
  refused. Host-tested.
- `d3d_vi.c` places GFX9 colour targets at 256-byte rows and Z buffers as
  SW_4KB_Z surfaces (no stencil plane), and converts a locked Z through
  `v9x_gfx9_zorder_band` a row of blocks at a time (host-tested round
  trip against the equation).
- `d3d_select.c` gives `ATI_SOC15` with `CAP_D3D` the VI device, and
  `cezanne_engine16.c` stamps `CAP_D3D` (word still "not-advertised",
  as Carrizo's).

**Run on M-VEYK4N, boots 209-210** (2026-12-19,
[record](../decisions/2026-12-19-cezanne-direct3d-first-light.md)):
V9XD32 at 32 and 16 bpp passes every test Carrizo passes except T21
(mipmaps), after textures moved to addrlib's 256-byte linear rows; no
engine timeouts; the CP ring's write pointer wrapped cleanly. Boot 211:
GFX9 mip chains' T# (no POW2_PAD, MAX_MIP, chain rows in the pitch
field): **V9XD32 `Result=PASS` at 32 and 16 bpp**. Next: stencil (T24),
then Phase 6's programs.

### Phase 5b: the Oland's DirectX 9 features (Michael, 2026-12-19)

The Cezanne runs the plain VI device (Carrizo's): one stage, no pixel
shaders, DXT, stencil, cubes or volumes, so V9XD32's T24 skips with
DDERR_INVALIDPIXELFORMAT. The Oland's device has them all, but its wide,
two-unit and indexed paths need vertex shaders that read through a V#
(MUBUF), written only in SI words (`si_shader.c`), and `vi_3d.c` builds
the V# for GFX6 alone. GFX9 has the same MUBUF layout with
buffer_load_dwordx4 at 17h, not 0Eh (aco_opcodes.py; LLVM's
gfx9_asm_mubuf.s: `buffer_load_dwordx4 v[5:8], v0, s[8:11], s3 idxen
offset:4095` is E05C2FFF 03020500), and the V#'s word 3 has SI's fields
in SI's places (Mesa gfx9.json SQ_BUF_RSRC_WORD3), so the SI V# stands.

- **a.** GFX9 MUBUF versions of the TL, TL2, wide and wide9 vertex shaders;
  `vi_3d.c`'s V# path for a GFX9 draw that asks for it; the Cezanne its
  own device table: two stages, indexed draws, pixel shaders 1.x, 2.0 and
  3.0, DX9 blend, bias, sampler, size and point, alpha targets, L16; no
  DXT, stencil, cubes or volumes, which the GFX9 post-pass still refuses.
  Gate: V9XD32 and the pixel shader probes on the card.
  **Done in source 2026-12-19, not run.** `si_shader.c`'s `_gfx9`
  programs; `vertex_resource` on the draw (vi_3d.h) selects the V# path
  on GFX9; `vi_cp.c` uploads the three slots on the Cezanne; `d3d_vi.c`'s
  two-unit and pixel shader gates take GFX9; select 26 gives the Cezanne
  `v9x_d3d_engine_vi_gfx9` (its limits: two stages, PS 3.0, DX9 blend,
  bias, sampler, size and point, alpha targets, L16), with the new
  `cube_textures_off` limit keeping cubes unclaimed. Indexed draws stay
  off: radeonsi writes VGT_INDEX_TYPE on GFX9 another way than the
  INDEX_TYPE packet vi_3d.c sends (recalled, not checked).
- **b.** Stencil: GC 9's DB stencil plane (a 1-byte SW_4KB_Z surface,
  DB_STENCIL_INFO SW_MODE, STENCIL_INFO2 EPITCH), placement, locks. T24.
  **Done in source 2026-12-19, not run.** `v9x_gfx9_zorder_stencil`
  places the plane after the depth's whole blocks (offset the depth's
  size; pitch on 64); `vi_3d.c` writes DB_STENCIL_INFO STENCIL_8 with
  SW_MODE 4, the plane's bases and STENCIL_INFO2's EPITCH (Mesa
  ac_descriptors.c's GFX9 DS state, gfx9.json fields), refusing stencil
  only over a linear depth or a Z16; the map post-pass and the depth fill
  move `stencil_low` there; the Cezanne's limits claim stencil 8 and
  DX9_STENCIL. Lock converts the depth cells only, as on VI.
  **Run, boots 213-217** ([record](../decisions/2026-12-19-cezanne-dx9-device-first-run.md)):
  two stages (T12, T13 two-unit) and stencil (T24, after `eng_soc15.c`
  got eng_vi.c's Z-fill routing and `fill_masked`) pass, V9XD32
  `Result=PASS` at 32 and 16 bpp. With DDI 8 stamped (boot 214) every
  DDI 8/9 draw, a built pixel shader over the wide VS, stopped the CP
  (fault 56493344h) and a mode set froze the machine. Cause (boots
  218-219, isolation draws and the hung batch's record): `d3d_vi.c`
  rewrote built pixel shaders into SI words on every chip. Fixed, DDI 8
  back (boot 221): V9XD32 PASS at 32 and 16 bpp with T19's pixel shaders,
  V9XD9 129 PASS / 12 FAIL (border, split U/V, a 13-wide chain's mips,
  decal alpha). Border tables on GFX9 and BC_SWIZZLE for the
  X-Z swapping selects (boot 223): V9XD9 134 PASS / 7 FAIL. A GFX9
  chain's pitch field (its rows) let through the TL draw's
  pitch-at-least-width check (boot 224): V9XD9 138 PASS / 3 FAIL, left
  TexAlpha9Decal. The decal stage (`color_input`, built PS op INPUT) on
  boot 227: V9XD9 141 PASS / 0 FAIL.
- **c.** DXT. Not linear: addrlib refuses a linear BC texture on GFX9
  (Gfx9Lib::ValidateSwModeParams, `isBc && texture`), as the Oland's
  sampler read no linear-aligned BC. BC takes the standard or display
  swizzle, so this slice is a port of addrlib's SW_4KB_S equation and
  GFX9's tiled mip layout (GetMipChainInfo, GetMipStartPos, the mip
  tail in MipTailOffset256B), with Lock converting through it as
  VI's 1D-thin BC does. **Done in source 2026-12-19, not run**:
  `gfx9_standard.c` ports the equation (host-checked against addrlib's
  micro-block and Morton route for every element at 1-16 bytes) and the
  chain (pinned by hand from the source); a DXT texture is placed as its
  whole chain, so the T#'s MAX_MIP (`texture_max_mip`) is the full chain
  whatever levels were made; Lock and TEXBLT go through the equation.
  A DXT cube is a thin 2D array of that chain (six layers); a DXT
  volume, which would be thick 3D blocks, is not taken, as on the Oland.
  Anisotropy: GFX9's S# keeps VI's fields (gfx9.json), so it is no
  longer dropped on GFX9. **Run, boots 229-230**: DXT (all six T19
  rows), volumes, anisotropy and indexed draws pass. A linear cube's
  level-0 faces sat one level-0 face apart, not addrlib's chain apart,
  so linear cubes are placed level-major and sampled at level 0. V9XD9
  158/0 and V9XD32 PASS at 32 and 16 bpp. DXT cubes and a linear
  cube's level 1 are unmeasured.
- **d.** Cubes and volumes in addrlib's linear layers
  (`v9x_d3d_vi_gfx9_layout`: each face or slice a layer holding the
  whole chain, ComputeSurfaceLinearPadding with numSlices); the T#'s
  cube DEPTH is the last layer on GFX9, not VI's LAST_ARRAY. With it,
  indexed draws: VGT_INDEX_TYPE (uconfig 3090Ch) in place of the GFX6-8
  INDEX_TYPE packet. **Done in source 2026-12-19, not run**: the agent
  was offline when the deploy was tried.

Known gaps for the first card run: the caps still advertise mipmaps,
cubes, volumes, DXT, anisotropy and stencil, so those draws are refused
(dropped) or degraded; textures keep VI's placement with the T#'s
explicit pitch, and no pitch but 256 bytes has been sampled on the card.
The owner's SYSTEM.INI has `Direct3D=2` (software); the run needs it
set to hardware.

Phase 1's open cases, 2026-12-18: after the owner's full-screen DOS box (boot 200) the next scratch check passed (CP-RUNNING, read pointer equal to write pointer). A run of half an hour (boot 202): check 6 passed at 31 minutes' uptime (same record).

Phase 2, the first draw: **done at boot 159** (2026-12-12): a solid
rectangle through the shader core into a linear 32 bpp target, every
pixel right ([record](../decisions/2026-12-12-cezanne-first-3d-rectangle.md)).
Built as a GFX9 mode of `vi_3d.c` and a once-a-session draw in the HAL,
not the standalone V9XRN3D probe planned above: the HAL already owns a
running CP and the window, and a probe would have had to bring the CP up
again. gpu_init needed nothing new: GB_ADDR_CONFIG and the golden
settings are the ring test's, and PA_SC_RASTER_CONFIG arrives set. GFX9
needs CB_MRT0_EPITCH (the pitch less one), which GFX8 has no equivalent
of; without it every row landed on row 0. Phase 3 (Gouraud, texture,
depth) is next.

Phase 6 of [ati-renoir-cezanne-gfx9.md](ati-renoir-cezanne-gfx9.md): the
graphics CP and Direct3D on M-VEYK4N's Cezanne (`1002:1638`). What is
already in place, all run on the machine at boots 90-92
([record](../decisions/2026-12-06-cezanne-psp-ring.md)):

- the PSP load of every engine's microcode from the HAL, once a session;
- DirectDraw on SDMA0;
- flips through DCN 2.1's HUBP0;
- the CP's ring test from the HAL, using boot 88's sequence: broadcast,
  GFXHUB VMID 0, golden settings, constants_init, CSIB plus the clear
  state, RLC restart, MEC unhalted.

The route is Carrizo's and Oland's ([ati-carrizo-gfx8-3d.md](ati-carrizo-gfx8-3d.md),
[ati-oland-gfx6-3d.md](ati-oland-gfx6-3d.md)): a standalone probe draws
and reads back each feature, then the HAL takes it over behind the
existing `d3d_vi.c` / `vi_cp.c` structure, then programs.

## What differs from Carrizo (GFX8), per Linux and Mesa

Unmeasured here unless a record is cited.

1. **The CP must stay running.** The ring test halts CE, PFP, ME and
   the MEC again afterwards, as the probe left them. 3D needs them
   running for the whole session. Two things are not known yet: whether
   that is safe with GFXOFF disabled, and how the CP's read pointer is
   reset on a second setup in one boot. The probe found it was not
   reset (boots 63-66), so the per-mode restart Carrizo does is not yet
   possible here.
2. **Registers.** SoC15 offsets (GC segments 2000h and A000h), not VI's.
   The context and SH register indices that `SET_CONTEXT_REG` and
   `SET_SH_REG` carry are offsets within their spaces. Many match VI;
   the GFX9 names and fields must be checked against `gc_9_0_offset.h`
   and `gc_9_0_sh_mask.h` one by one. Examples: CB_COLOR*_BASE_EXT, and
   DB_Z_INFO's SW_MODE in place of a tile index.
3. **Surface layout.** GFX9 has swizzle modes, not GB_TILE_MODE tables.
   A colour target and textures may be linear (SW_LINEAR), and the
   desktop and DirectDraw heap already are. The depth buffer is the open
   question: Linux and Mesa never give the DB a linear surface on GFX9,
   and whether the DB accepts one is unmeasured. If it does not, a Z
   buffer needs a Z swizzle mode, and CPU locks of it need Mesa
   addrlib's address equations, ported and host-tested. This takes the
   place of `d3d_vi_map.c`'s 1D-tiled map.
4. **Shader stages and ISA.** Without tessellation or GS, GFX9 still
   runs the vertex shader on the hardware VS stage (SPI_SHADER_PGM_*_VS)
   and the pixel shader on PS. The merged LS-HS and ES-GS stages are not
   used. The ISA is Vega's; it is close to GCN 3, whose words
   `vi_shader.c` emits, but every instruction the bring-up programs use
   is checked against AMD's *Vega Instruction Set Architecture*
   reference before a host test pins its word.
5. **Memory.** VMID 0 now has GFXHUB set up: a 2 MiB GART at GPU
   address 0, and the system aperture over the carve-out at
   F4_0000_0000. Shader code, vertices, textures and targets are
   carve-out MC addresses, as SDMA's are. Whether the shader engines'
   fetches (UTCL1/L2) translate them as the CP's did is part of the
   first draw.
6. **Fences and caches.** The end-of-pipe fence and cache actions are
   GFX9's RELEASE_MEM and ACQUIRE_MEM (`gfx_v9_0_ring_emit_fence`), not
   VI's EVENT_WRITE_EOP and SURFACE_SYNC. HDP is flushed between CPU
   writes and a kick, as SDMA's path does.
7. **Render backends.** `gfx_v9_0_setup_rb` reads the enabled RBs and
   writes PA_SC_RASTER_CONFIG for this part's SE/RB count. These are
   read first, not assumed.

## Phases

0. **Read-only facts** (V9XRNAU additions, no writes):
   - CC_RB_BACKEND_DISABLE, GC_USER_RB_BACKEND_DISABLE,
     CC_GC_SHADER_ARRAY_CONFIG and the CU masks;
   - GB_ADDR_CONFIG after the golden settings;
   - SPI and SQ status, with the CP running and halted.
   - Gate: host tests, recorded values.
1. **The CP left running.** The ring test, then the CP and MEC left
   running. A second scratch test after a minute, after a mode switch,
   and after a DOS box. The read-pointer reset Linux uses on resume
   (CP_RB0_CNTL RB_RPTR_WR_ENA and CP_RB0_RPTR_WR, or a full
   cp_gfx_resume), tried in a probe first.
   - Gate: every scratch test passes; DirectDraw and flips unaffected.
2. **gpu_init and the first draw.** `gfx_v9_0_constants_init` and
   `setup_rb` for GC 9.3 as a generated, host-tested list (as
   `cik_gpu_init_tables.c`). Then a `V9XRN3D` probe on `V9XCK3D`'s
   pattern: a solid rectangle into a linear 32 bpp target in the
   window, read back exactly.
3. **Gouraud, texture, depth.** A Gouraud triangle; a linear 16 and
   32 bpp texture, modulate and bilinear; then Z16 and Z24: first a
   linear depth surface (the measurement), and if the DB refuses it,
   the Z swizzle and the addrlib port.
   - Each step is read back exactly, the Oland way.
4. **The GFX9 shader words.** `vi_shader.c`'s programs checked
   instruction by instruction against the Vega ISA, with a GFX9 mode
   only where an encoding differs.
   - Gate: a host test pins every word.
5. **Direct3D HAL.** `vi_cp.c` and `d3d_vi.c` in a GFX9 mode (or
   `d3d_gfx9.c` if the differences outgrow a mode). The CP's ring shares
   the window with SDMA's, with the window grown if needed.
   `V9X_DD_ENGINE_CAP_D3D` is stamped once V9XD32 passes at 16 and
   32 bpp. The owner's DxDiag then shows the DDI it reports.
6. **Programs.** 3DMark 2000 and 2001 SE, Quake 2 and 3 through the ICD,
   a Glide game, with scores recorded, not chased.

## Unknowns that need a measurement

- Whether the CP and MEC can run for a whole session (GFXOFF disabled
  once, at load), and whether ReBIOS's VBE mode sets disturb them.
- The CP read-pointer reset on a second ring setup in one boot.
- Whether GFX9's DB takes a linear depth surface.
- Whether VMID 0's shader-engine fetches of carve-out MC addresses work
  with the GFXHUB setup the probe used. The hub page is the zeroed
  window page, and the system aperture is as ReBIOS left it.
- The RB/SE/CU configuration ReBIOS leaves.

## Risks

- **One remote machine, an owner with limited time.** Every draw probe
  needs a session, and a GPU hang needs a power cycle. Read-back probes
  stay small and stop at their first wrong pixel.
- **Depth.** If the DB needs a Z swizzle mode, CPU locks of depth
  surfaces need the address equations, a larger piece than every other
  phase here.
- **_TEXT.** The ati image's 16-bit segment has 147 bytes left. The 3D
  code lives in the HAL, and the 16-bit side only stamps a capability
  bit, but any 16-bit addition has to move something out.

## Decisions for Michael

1. Whether 3D on the Cezanne is wanted now, or the branch merges with
   DirectDraw, flips and audio first.
2. If the DB refuses linear depth: port Mesa addrlib's GFX9 Z equations
   (MIT), or ship without a CPU-lockable Z buffer (Z locks emulated or
   refused).
