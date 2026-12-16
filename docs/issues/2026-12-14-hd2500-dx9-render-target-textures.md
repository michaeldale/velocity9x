# HD 2500: DirectX 8/9 refuse A8R8G8B8 render-target textures; Madagascar dereferences the null raster

Opened 2026-12-14 from [GitHub issue 50](https://github.com/michaeldale/velocity9x/issues/50)
(Avon1, M-KCC008, Intel HD Graphics 2500 `8086:0152`, Windows 98 SE,
DirectX 9.0c). Reports V9X-7WMDET (Madagascar) and V9X-R9E5NT (NFS
Underground). Evidence:
[hd2500-madagascar-rt-texture-2026-12-14/](../probe/hd2500-madagascar-rt-texture-2026-12-14/).

## Reported

- Madagascar plays its intro movies, then crashes.
- Need for Speed Underground shows its main menu with nothing on it.
- Toggling KernelEx did not help.

The two reports carry the same seven files (same sizes, same V9XTRACE.INI
hash): R9E5NT holds nothing about NFS Underground. Both were taken with
build `2832e696` (a dev build the -ox probe run installed) and a
V9XTRACE from `98d7ac50`, so the snapshot read `abi-mismatch`.

## Madagascar, measured

Reproduced on M-KCC008 with main `b4903748` installed by the release
runner (6 of 6 probe runs exit 0): the same access violation at
`0x0044305A`, EAX 0. The HAL's last calls were the movie's flips (459
answered DDERR_WASSTILLDRAWING, then one accepted), a CanCreateSurface
and CreateSurface for a video-memory Z buffer, then the fault. The
machine restarted after it (boot 83).

The fault is in `Game\Game.exe` (RenderWare: `_rwcseg`, `_rwdseg`), not
the HAL ([disassembly](../probe/hd2500-madagascar-rt-texture-2026-12-14/game-exe-at-fault.txt)).
The function calls the raster create at `0x4E2BB0` twice for 512x512:
flags `505h` (a camera-texture raster, 8888), result to `[esi+50h]`, then
flags `1` (a Z raster), result to `[esi+54h]`. It then reads
`[[esi+50h]+20h]` unchecked. The first create returned null; the Z
buffer, the one surface the HAL saw, was made.

## Why the create fails

`D3D8FMT.EXE` (tools\diag\d3d8_formats_win32.c, extended for this with
X8R8G8B8-desktop rows and a Direct3D 9 section) on both machines:

| Render-target texture | HD 2500, X888 | HD 2500, 565 | HD 4600, X888 | HD 4600, 565 |
|---|---|---|---|---|
| A8R8G8B8 (D3D8 and D3D9) | 8876086A | 8876086A | **OK** | 8876086A |
| X8R8G8B8 | OK | 8876086A | OK | 8876086A |
| R5G6B5 | 8876086A | OK | 8876086A | OK |

The DDI 8 format list (`d3d_caps8.c`) offers no `OFFSCREEN_RENDERTARGET`;
a texture target is allowed only in the display's format
(`SAME_FORMAT_RENDERTARGET`), or A8R8G8B8 on X8R8G8B8 through
`SAME_FORMAT_UP_TO_ALPHA_RENDERTARGET`, set where the engine's limits
claim `alpha_targets`. Haswell's do; Ivy Bridge's table
(`v9x_d3d_ivb_limits`, d3d_hsw.c) stops before that field, so it is 0 on
the HD 2500, though the draw code that keeps A8R8G8B8 alpha is the same.

## Fix, untested on an Ivy Bridge

Branch `ivb-alpha-targets`: `v9x_d3d_ivb_limits` gains `stencil_bits` 0,
`dx9_features` 0 and `alpha_targets` 1. `run-checks.ps1` passes. Not
yet run: M-KCC008 went offline at about 21:56Z after a reinstall of the
unchanged build that never reached its desktop. Owed there: D3D8FMT
showing A8R8G8B8 render-target textures OK on X888, then Madagascar.

Sandy Bridge's table is left as it is: Gen6 builders, alpha unchecked.

## NFS Underground

Not investigated: the report holds Madagascar's files. Its menu is
render-to-texture too, which this may or may not explain; to be run
after the fix. It is SafeDisc (`SECDRV.SYS`) and needs its disc mounted.

## Not this

A comment on issue 50 quotes a "fix" that pastes an obfuscated command
into PowerShell to download and run a remote script. It is unrelated to
anything here and must not be run.

## 2026-12-14: merged untested

Michael merged the fix (`a3625775`) to main without an Ivy Bridge run,
M-KCC008 being offline. Still owed there: D3D8FMT showing A8R8G8B8
render-target textures OK on the X888 desktop, Madagascar past its
intro, and NFS Underground's menu.

Test build posted on the issue: `velocity9x-1.8.0-2d647b1d-intel-gma-hd2500-rt-test.zip`
(intel-gma package at `2d647b1d` with a TESTBUILD.TXT, SHA-256
`F8E7CB7C6959B7EB4A85C1A4DF46FB68F47DD4AB1DFFA60E2703DBBD8212C3DD`). The
reply asks for Madagascar past its intro, the NFS Underground menu, and a
V9XTRACE report if either fails. Not run on an Ivy Bridge yet.

## 2026-12-14: the fix on M-KCC008 (boot 86, `2d647b1d`)

Avon1 installed the test build and reported V9X-03BBAW: Madagascar
reaches its main menu, "screen looks teared in monitor"; NFS Underground
unchanged. That report's V9XTRACE.INI is the old `b4903748` fault (dated
before the install), not a new one. Its desktop is 1024x768 at 16 bpp,
not the 32 bpp the test asked for; the game sets 800x600x32 itself.

Run here over the relay on the same boot:

- **D3D8FMT**: A8R8G8B8 render-target textures on the X888 desktop now
  return OK in Direct3D 8 and 9, as on the HD 4600; on 565 still
  8876086A, as on the HD 4600
  ([after](../probe/hd2500-madagascar-rt-texture-2026-12-14/D3D8FMT-hd2500-M-KCC008-2d647b1d.TXT),
  [before](../probe/hd2500-madagascar-rt-texture-2026-12-14/D3D8FMT-hd2500-M-KCC008.TXT)).
- **Madagascar**: launcher, Play, title screen, main menu, the autosave
  notice and the menu's camera fly-through, about six minutes, no fault
  (`WatchFault*` 0). The crash is fixed.
- **NFS Underground**: not reached. Started by the agent, `Speed.exe`
  sat on its SafeDisc splash for over three minutes and was killed. A
  start from Avon1's own shortcut (or with the disc image mounted) is
  needed.

### The tearing: draws go into the page on screen

The snapshot taken with Madagascar running
([V9XSNA7](../probe/hd2500-madagascar-rt-texture-2026-12-14/V9XSNA7-madagascar-2d647b1d.INI)):

| Counter | Value |
|---|---:|
| `FlipHandled` | 25,932 |
| `FlipDeclined` | 0 |
| `TimeEngineDrawCalls` | 6,500,554 |
| `DrawsIntoPresented` | 6,366,812 |

98% of the engine draws were aimed at the page the last flip put on
screen. The present trace says the same frame by frame: flip accepted to
offset 0, flip done at 0, first draw at 0; then the same at `1D4C00h`.
So each frame is drawn into the visible page while the other one sits
idle, which is what a torn picture on the monitor looks like.
Screenshots cannot show it here (one every 30 s through the relay).

On every healthy flipping run in the records this counter is 0 or near
it: the Haswell 3DMark 99 flicker (2026-10-17) read 300,727 before the
flip fix and 0 after, and the 1.7.0 release checks read 0 on every card
but this one (300,192 of 9.0M draws over Avon1's own session, games
unknown). Flips are handled here, so this is not the declined-flip case:
the Direct3D 9 target binding follows the flip onto the wrong surface.
Not investigated further yet; whether Direct3D 7 games on this machine
do the same is not known.

### The handle names the front; fixed by rebinding at DDI 8

Same day, boots 87-88 on M-KCC008, HAL built from `c6ab3041` plus the
change (dirty), installed by WININIT rename, hash checked.

**A test that does Madagascar's calls is clean.** V9XD9's new RTFlip9 row
(`/rtflip:N`, tools\diag\d3d9_probe_win32.c): full screen, X8R8G8B8, one
back buffer, DISCARD; each of 300 frames draws into a 256x256 A8R8G8B8
render-target texture, sets the back buffer again, draws, presents.
`DrawsIntoPresented` stayed 0 on the i5-4570 (boot 498) and on M-KCC008,
with the back buffer fetched once (1), every frame (2), never re-set (3),
and at INTERVAL_IMMEDIATE (4). So neither Ivy Bridge nor the call pattern
alone does it.

**The present trace now records SETRENDERTARGET** (kind 4: the handle,
whether it resolved to the primary and whether it was found away from the
surface CreateSurfaceEx recorded, and the offset bound). Madagascar,
boot 87 ([snapshot](../probe/hd2500-madagascar-rt-texture-2026-12-14/V9XSNA7-madagascar-setrt-trace-boot87.INI)):

| Flip to | SETRENDERTARGET | Resolves to | First draw |
|---|---|---|---|
| `1D4C00` | handle 3 | primary, `1D4C00` | `1D4C00` |
| `0` | handle 2 | primary, `0` | `0` |

RTFlip9 on the same HAL ([snapshot](../probe/hd2500-madagascar-rt-texture-2026-12-14/V9XSNA7-rtflip1-boot87.INI)):
after the flip to `0` it sends handle 2, which the back surface holds
(`300000`); after the flip to `300000`, handle 1, again the back. Each
handle stays with one page through the flips (the 2026-11-01 Haswell
finding), and the runtime alternates them; in RTFlip9 it asks for the
back page, in Madagascar for the front. The runtime there is one flip
out of step with DirectDraw. What puts it there is not found: not
`WASSTILLDRAWING` (variant 4 met none, and Madagascar's 19,091 came with
its DirectDraw movies), not the chip.

**Fix.** Direct3D 8 and 9 cannot render into the front buffer of a flip
chain; only back buffers are swap-chain targets. So at DDI 8 and 9
(`context->ddi8`), a SETRENDERTARGET that resolves to a flip chain's
primary is rebound to the chain's back buffer
(`v9x_d3d_ddi8_chain_back`, d3d_core.c). DDI 7 is unchanged, where a
primary target can be meant. Madagascar on boot 88
([snapshot](../probe/hd2500-madagascar-rt-texture-2026-12-14/V9XSNA7-madagascar-rebound-boot88.INI)):
every SETRENDERTARGET rebound, the first draw after each flip on the
back page, `DrawsIntoPresented` 0 over 5,169 flips and 1,095,089 engine
draws (98% before); title and fly-through render as before. RTFlip9 (1)
on the same HAL: 300 flips, `DrawsIntoPresented` still 0. Whether the
monitor shows the tearing gone is for Avon1 to say.

### Avon1's run on the rebind HAL: footprints white (V9X-52Z8BX)

Avon1, same day, boot 88 HAL (`c6ab3041-dirty`): "Madagascar runs
significantly better", but the character's footprints are drawn wrong.
In the [screenshot](../probe/hd2500-madagascar-rt-texture-2026-12-14/madagascar-footprints-avon1.png)
they are solid white rectangles on the pavement, where textured paw
prints belong. Harry Potter and the Prisoner of Azkaban (DX9) "runs
well". NFS Underground unchanged; Avon1 suspects a bad ISO and will try
it on Windows 7.

The report's snapshot, Madagascar in a level at 1024x768x32:
`FlipHandled` 16,295, `DrawsIntoPresented` 0, so the tearing does not
return. A lead for the footprints, not proven: `NoHandleWithUv` 14,893
and `NoHandleWhite` 5,505, batches drawn with no texture bound whose
texture coordinates vary across the triangle, the signature the counter
was added for (a Rage XL's lost lightmaps). Not yet known which texture
those batches should have had, or why the HAL sees none (a stage other
than 0, a format, or a handle). The report's V9XTRACE.INI is the stale
`b4903748` fault again.

### A decal stage bound no texture; fixed on Gen7

`v9x_d3d_dp2_express_stage` (d3d_core.c) turns a DX6+ stage 0 into the
DX5 texture blend and binds the texture only when the stage's colour
reads it. A decal - the vertex's colour as it is (SELECTARG of DIFFUSE)
and the texture's alpha (SELECTARG or MODULATE of TEXTURE) - therefore
bound none, and drew as the vertex's colour at the vertex's alpha: a
solid quad. The census fits: the last untextured batch blended
SRCALPHA/INVSRCALPHA (`NoHandleLastState` 01010605h).

**Reproduced on the i5-4570** (the same core and Gen7 draw code) with a
new V9XD9 row, `TexAlpha9`: a green-vertex quad, a red texture of alpha
40h, blended over (40h, 60h, 80h). On the boot 498 HAL the decal case
read `FF00FC00`, solid green (expected `FF308860`); the control, colour
MODULATE of texture and vertex, read `FF304860`, right. Not yet shown
that Madagascar draws its footprints so: the HAL now logs
`tex-alpha-only` to V9XD7.LOG the first 16 times a stage is met that it
cannot bind, for the next run on M-KCC008 (offline since about 07:33Z).

**Fix.** `v9x_d3d_state_stage0_color_input` (d3d_state.c, host-tested
first) recognises the decal stage and names its alpha op. An engine
whose limits set the new `color_input` binds the texture for it and is
told `V9X_R3D_COLOROP_INPUT` with the alpha op, as MODULATE2X is told;
Haswell and Ivy Bridge set it, and their pixel-shader generator gains a
colour op `INPUT` (the input moved through, the texel read for its alpha
only; hsw_eu.c, host-tested first, the kernel-size model in
test_intel_hsw_pipe.c updated). Every other engine draws such a stage as
before.

On the 4570, boot 499, with the fixed HAL by WININIT rename (hash
checked): `TexAlpha9Decal` `FF308860`, exact, `TexAlpha9Modulate`
unchanged; V9XD9 `Result=PASS`, 156 rows passing, none failing
([V9XD9.TXT](../probe/hd2500-madagascar-rt-texture-2026-12-14/i5-4570-V9XD9-texalpha-fix-boot499.TXT));
V9XD32 `Result=PASS`. Not run on the HD 2500 or in Madagascar yet.

Test build posted on the issue: `velocity9x-1.8.0-82c2d9d2-intel-gma-hd2500-decal-test.zip`
(intel-gma package at `82c2d9d2`, clean tree, with a TESTBUILD.TXT;
SHA-256 `501810E2F2DA0C96614468EB8A4DB40A81AA9F4F571D66F866B06602F8B6EB3B`).
The reply asks whether the footprints are right, whether anything else
changed, and for a report after playing either way (the
`tex-alpha-only` lines in its V9XD7.LOG will say whether the footprints
are such a stage).

## 2026-12-16: the decal fix did not cure the footprints; seen here, cause open

Avon1 on released 1.8.0 (`fbfe582b`, V9X-19022N): still solid white
rectangles. The decal stage of 2026-12-14 is therefore not the cause, or not
all of it.

**The `tex-alpha-only` lines were a false lead.** Avon1's V9XD7.LOG has 48.
All name SELECTARG2 of DIFFUSE for colour and alpha both (`00000003
00020000 00000003 00020000`): TEXTURE is only the argument not selected, so
the stage reads no texture. The condition that logs them looks at both
arguments whatever the op, and fires when a state is set, not at a draw.

**Reproduced over the relay on 1.8.0, boot 92.** Madagascar from Avon1's
save (copied first, unchanged after): the zebra stamps while it stands idle
and leaves a white square under its hoof
([crop](../probe/hd2500-madagascar-rt-texture-2026-12-14/madagascar-hoofprint-fbfe582b-crop.png)).
The game did not react to simulated walking keys. Screenshots catch the
half-drawn page; `V9XTRACE -grab:1x1` gives whole frames.

**A lead, not proven.** The session's [snapshot](../probe/hd2500-madagascar-rt-texture-2026-12-14/V9XSNA7-avon1-V9X-19022N.INI)
has `NoHandleWhite` 2,680 and `NoHandleWithUv` 2,783: white draws with
texture coordinates and no texture. `DrawsHandleUnresolved` and
`D3dTextureTableFull` are 0, but a TEXTUREMAP handle that names no known
surface leaves stage 0 empty and is counted nowhere
(`v9x_d3d_ddi7_texture`).

**State of the machine.** Boot 93 has a diagnostic build (main `8f2da55c` and
an uncommitted logger that writes `C:\V9XDIAG\V9XFOOT.LOG`). It went offline
about two minutes after that boot, before any probe ran, as it did on
2026-12-13. Owed: the log with a print on screen, then a proper build put
back.

## 2026-12-16 (later): the footprints are the texture factor; fixed

**Cause, measured.** M-KCC008 came back (boot 94) with the logger on it. The
one small draw under the hoof that differs from the rest
([log](../probe/hd2500-madagascar-rt-texture-2026-12-14/V9XFOOT-boot94.LOG),
[the patch](../probe/hd2500-madagascar-rt-texture-2026-12-14/footprint-logger.patch.txt)):

| State | Value |
|---|---|
| Colour | SELECTARG2 of **TFACTOR** |
| Alpha | MODULATE of TEXTURE and DIFFUSE |
| Blend | SRCALPHA, INVSRCALPHA; alpha test GREATER 2 |
| Texture the game bound | a live one (handle 5A7h) |
| Texture the driver drew with | none |
| Vertex colour | FFFFFFFFh |

So the print is one constant colour cut out by the paw's alpha. The 2026-12-14
decal rule takes the colour from the vertex only. For the factor the driver
bound no texture and drew the vertex's colour: a solid white quad.

**Fix.** `v9x_d3d_ps_fixed_needs` (d3d_ps.c) decides which fixed-function
stages are drawn by a program. The programs could read the factor already; the
rule did not ask for one. It does now, for any colour or alpha op that reads
the factor. An argument that is named but not selected still asks for nothing.
A host test that said "a factor alone is no reason" (2026-11-13, a choice of
scope and not a measurement) is turned round. It applies to every engine that
runs shader programs.

**Checked.**

- Host tests: the new cases failed first. `run-checks.ps1` passes.
- V9XD9 has a new case, `TexAlpha9Factor`. On the i5-4570 it reads `FF00FC00`
  before, the same solid quad, and `FF3048A0` after, exact. The release probes
  keep their verdicts.
- M-KCC008, boot 95, built `bb9dace6-dirty`: 6 of 6 probe runs exit 0.
  Madagascar's hooves leave dark prints in the shape of a hoof
  ([after](../probe/hd2500-madagascar-rt-texture-2026-12-14/madagascar-hoofprints-fixed-boot95.png),
  [before](../probe/hd2500-madagascar-rt-texture-2026-12-14/madagascar-hoofprints-white-boot94.png)).
  `NoHandleWhite` 0 (2,680 before), `DrawsIntoPresented` 0, no timeouts
  ([snapshot](../probe/hd2500-madagascar-rt-texture-2026-12-14/V9XSNA7-madagascar-fixed-boot95.INI)).
- VMware guest, boot 64: 6 of 6 probe runs exit 0, V9XD9 exits 0 with
  `TexAlpha9Factor` exact.

**Not checked.** The other engines that run shaders (GMA 900 to 3150, GeForce
210, FX 5200, the Radeons): the rule is shared and was not run there. Engines
without shaders draw such a stage as before, white. NFS Underground is still
open.

The diagnostic build is gone from the machine, and Avon1's saved game is
unchanged.
