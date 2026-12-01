# RV280 refuses every colour-keyed draw: Croc's sprites in black boxes

Date: 2026-11-30. Reporter: vico (VOGONS t=112189, post 1460012),
Radeon 9200 SE `1002:5964` on Windows 95, build `1.2.0 b04984b1` (main
after the colour-key-blits merge). Status: fixed on branch
`rv280-alpha-key` by the alpha-test keying, run on vico's card
(2026-12-01, below); previously open. Cause in the code
found; the chroma-key test build (703adc61) hangs vico's PC in Croc,
cause not isolated; test build 2 (57aab177) keys by the alpha test,
unmeasured.

## What is seen

After the managed-texture fix
([issue](2026-11-29-colour-keyed-managed-textures-never-upload.md))
Croc draws textured on vico's card. vico: "some objects, text, gems, and
even the lava appear inside a black box". The grabs show the gems, the
HUD's gem and lives icons and the heart each drawn on a black square
([gems](../probe/vico-rv280-win95-croc-2026-11-30/croc-gems-black-boxes-grab2.png),
[lava level](../probe/vico-rv280-win95-croc-2026-11-30/croc-lava-gems-black-boxes-grab6.png)).
The bee's translucent wings draw correctly. The lava in grab 6 shows no
box; the frame vico means was not grabbed.

The same boxes were seen on the GMA 950 with the fix, where they are
[Gen3 never honouring texture colour keys](2026-10-15-gen3-draws-the-colour-key.md).

## What the driver recorded

`V9XSNA3.INI`, the Croc run (`CROCD3D.EXE`, one D3D context, 1024x768x16):

| Counter | Value |
|---|---|
| `TexturePlaced` | 756 |
| `D3dColorKeySets` | 1510 |
| `BatchesEngineRefused`, `M64Refused` | 7376 |
| `M64TexOpRefused` (last refusal reason) | 8, `V9X_D3D_RV280_REFUSE_COLOR_KEY` |
| `DrawsNoHandle` | 19193 |

## Cause, from the code

`d3d_rv280_map.c` refuses any draw with `COLORKEYENABLE` on a texture
that carries a source key ("The texture unit's chroma key is not built
yet"), and `d3d_rv280.c` does not claim `D3DPTEXTURECAPS_TRANSPARENCY`.
A refused batch is answered DD_OK and dropped
(`d3d_core.c`, `batches_engine_refused`). So 7376 keyed batches were
not drawn at all.

Not established: which draws make the black boxes. A dropped batch
draws nothing, so the boxes are draws that reached the engine: either
the same sprites drawn with the key off, or Croc choosing another path
because TRANSPARENCY is not claimed. No proxy log or per-draw trace from
vico's run shows which.

## What a fix needs

The R100/R200 texture unit has a chroma key: `PP_MISC` (0x1c14)
`CHROMA_FUNC` bits 17:16 and `CHROMA_KEY_ZERO` bit 18, and
`PP_TXFORMAT_n` `CHROMA_KEY_ENABLE` bit 29 (Mesa 7.4.4 `r200_reg.h`
lines 43-48 and 919; `radeon_reg.h` the same for the R100). Neither
Mesa driver programs it. The key colour's register is not in
`r200_reg.h`; the R100's 3D colour compare is `CLR_CMP_CLR_3D` 0x1a24
and `CLR_CMP_MASK_3D` 0x1a28 (`radeon_reg.h` 204, 213), and whether the
R200 keeps them there is unmeasured. The RS690 path keys the same way
(chroma key in FORCE mode after rewriting colour matches into the key,
`d3d_rs690.c` `v9x_d3d_rs690_apply_key`) and can be the model.

The only RV280 the project has reached is vico's (`M-HNBJNV`, offline
since 2026-11-18).

## Test build (703adc61, 2026-11-30)

`velocity9x-1.2.0-703adc61-ati-rv280key-test.zip`, for vico (handed
to Michael to send), not run anywhere yet. A keyed draw sets `PP_TXFORMAT_0` bit 29 and
`PP_MISC` `CHROMA_FUNC` NEQUAL, and writes the key to
`CLR_CMP_CLR_3D` (1A24h) and a colour-only compare mask to
`CLR_CMP_MASK_3D` (1A28h): 565 FFFFh, 1555 7FFFh, 4444 0FFFh, 32-bit
00FFFFFFh, because the RS690's chroma key was measured comparing alpha
bits too. TRANSPARENCY is claimed; keyed draws count in
`D3dColorKeyDraws`. Host tests for the builder and the map were seen
failing first.

What vico's run should tell apart, from V9XD32 T20 `ColorKey` (an
RGB565 texture keyed on green, over grey) and Croc's grabs:

| Result | Reading |
|---|---|
| grey where green was, the other texels drawn | the hypothesis holds |
| green drawn, `D3dColorKeyDraws` non-zero | the enable or the key register is wrong |
| nothing drawn where the texture is | NEQUAL is inverted, or the mask/key never matches the other way |
| black where green was | the unit zeroes the texel rather than killing it (KEY_ZERO behaviour) |

### vico's result (2026-11-30): Croc hangs the whole PC

vico: "with these drivers, Croc causes the PC to crash completely".
`ATIRadeon9200SE_V9XDIAG3.ZIP` holds only `V9XBOOT.INI` (`enable-ok`,
byte-identical to the previous run's apart from one digit, and it
carries no build id), `V9XDDH.INI` (`setinfo-ok`) and `V9XESC.INI`. No
`V9XD32.TXT`, no snapshot, no grab: whether V9XD32 was run, and T20's
result, are not known, and nothing in the zip proves which build was
installed.

What the hang does and does not say: with 703adc61 the 7376 keyed
batches that were dropped now reach the engine, with TRANSPARENCY
claimed, chroma enable in `PP_TXFORMAT_0`, NEQUAL in `PP_MISC` and two
writes to 1A24h/1A28h. Any of these can be what stops the machine: a
register that is not the colour compare on the R200, or a keyed draw
that hangs for another reason once it is no longer dropped. Not
distinguished by this run.

### The registers, looked up (2026-11-30)

No source names the R200's 3D key colour register. Linux's command
checker lists the registers a stream may write per chip
(`drivers/gpu/drm/radeon/reg_srcs/r100`, `rn50`, `r200`; 3.2.73):
1A24h and 1A28h are on none of the three, and `r200_packet0_check`
rejects an unlisted register ("Forbidden register"). The only colour
compare listed is the 2D one, 15C0h-15CCh. `radeon_reg.h` names
`CLR_CMP_CLR_3D` 1A24h and `CLR_CMP_MASK_3D` 1A28h for the R100 only;
the R200's texture unit 0 block (2C00h-2C1Ch) has every slot named and
none is a key. The R300 has one (`R300_TX_CHROMA_KEY_0` 4580h,
`r300_reg.h`). AMD's R3xx guide on x.org could not be fetched (403). So
no open driver has written a 3D chroma key on an R100 or R200, and
703adc61's two writes are the first suspect for the hang, unproven.

## Test build 2 (57aab177): keyed by the alpha test

The chroma key is gone; the builder is back to its state before
703adc61. A keyed draw rewrites level 0's texels so those matching the
key have alpha 0 and adds an alpha test GREATER 0, as the ViRGE keys
(`d3d_rv280_map.h`). RGB565 texels are converted in place to ARGB1555,
recorded per surface in the alpha-mask table so they are not converted
twice. No register outside what earlier builds wrote on this card.
`velocity9x-1.2.0-57aab177-ati-rv280key2-test.zip` (SHA-256
`B5A515B8...35C8C8`), with V9XD32 and a TESTBUILD.TXT asking for
V9XD32 before Croc and the folder sent even after a crash. Not run
anywhere yet.

### vico's result (2026-11-30): Croc closes at once

vico: "The game closes as soon as it starts; there's no chance to take
screenshots." `ATIRadeon9200SE_V9XDIAG4.ZIP`
([files](../probe/vico-rv280-win95-croc-2026-11-30/diag4-57aab177-croc-closes/)):
`V9XBOOT.INI` `enable-ok` at 1024x768x16, `V9XDDH.INI`, `V9XESC.INI`,
and one `V9XD32.TXT`, from the `/ddi5` run: `SetModeHr=0x80004005`,
`Result=NO-MODE`. V9XD32 asks for 32 bpp unless given `/bpp16`, and
Windows 95's DirectDraw cannot change the colour depth without a
restart, so no test ran. The instructions were wrong: on Windows 95 it
must be `/bpp16`. No snapshot after Croc, so how it ended (a fault in
the HAL, or Croc quitting on a refusal) is not recorded.

What both test builds share, against b04984b1 where Croc drew with
black boxes: TRANSPARENCY is claimed, and keyed draws reach the engine
instead of being dropped. 57aab177 writes no register 703adc61 wrote
beyond those b04984b1 already used, yet Croc still does not get going.
So the two failures may have one cause, and it is not the chroma
registers alone. Not distinguished: Croc behaving differently once
TRANSPARENCY is claimed (b04984b1's Croc keyed without it), or a keyed
draw itself (the texel pass, or the alpha test it adds).

## Test build 3 (63d9fb18): TRANSPARENCY withdrawn

Build 2 with one change: `D3DPTEXTURECAPS_TRANSPARENCY` is no longer
claimed. Keyed draws stay on the alpha-test path. If Croc starts and
`D3dColorKeyDraws` counts its keyed draws, the claim is what stopped
it; if Croc still closes, the keyed draws are. V9XD32's T20 draws and
records the key points (`T20Ok` bits 8-11) with or without the claim;
they are then left out of its verdict. TESTBUILD.TXT now says
`/bpp16`, and asks for V9XTRACE right after Croc closes.
`velocity9x-1.2.0-63d9fb18-ati-rv280key3-test.zip`. Not run anywhere
yet.

## Fixed and run on vico's card (2026-12-01)

vico registered the Windows 95 machine for remote help (M-QG2BZC, PII
300, 9200 SE `1002:5964` with its second head `5D44`, 1024x768x16), so
the runs below were made there by the agent. Evidence:
[`vico95-croc-alpha-key-2026-12-01/`](../probe/vico95-croc-alpha-key-2026-12-01/).

**Build 2's "closes at once" was probably not the driver.** Build 3's
fault capture on that machine is `C0000094` at `0043444D`, Croc's own
CD-track picker dividing by (tracks - 1)
([2026-11-29 record](2026-11-29-colour-keyed-managed-textures-never-upload.md)).
No snapshot was taken after build 2's Croc, so it is inference.

**Main (3b9d9068), boot 9.** Installed 8 of 8, every probe passes.
`CROCD3D.EXE` runs two minutes without a fault (`croc.exe` is the
software build and stops with its own "unable to get a DirectDraw
screen", not tested further). `TexturePlaced=933`, so the managed-texture
fix works here, but `M64Policy08=561,454` keyed draws refused and
`D3dColorKeyDraws=0`; the intro shows one character on black
(`main-3b9d9068/croc-intro-grab5.png`).

**The fix (branch `rv280-alpha-key`).** Builds 1 to 3 onto main: the
chroma-key commit and its reversal, so no chroma register is written,
the alpha-test keying of 57aab177 (key-matching texels rewritten to
alpha 0 once per upload, RGB565 converted to ARGB1555, an alpha test
GREATER 0), and TRANSPARENCY not claimed (63d9fb18). On main the keying
reads the corrected `V9X_DDRAWISURF_HASCKEYSRCBLT` (800h, a8d36029); on
the old branch it read DirectDraw's software-key bit, so builds 2 and 3
may never have keyed at all.

**Run (e4579ff3, boot 11).** The install's `reset` never happened on
this board (boot 10 stayed up an hour, the job pending); a `reboot`
applied the staged files, and the HAL's SHA-256 matched the build.

- V9XD32 `/bpp16`: PASS. T20's key points all pass (`T20Ok` FF03h):
  the key texels show the grey behind (`T20KeyGone=8410`), red, blue
  and white drawn.
- Croc, two minutes, no fault: `D3dColorKeyDraws=377,791`,
  `D3dColorKeyRewrites=825`, no reason-8 refusal. The title demo draws
  whole: the stair hall with its windows, the lava level, the logo and
  gems, no black boxes (`alpha-key-e4579ff3/croc-hall-grab5.png`,
  `croc-lava-grab3.png`).
- Behind the key refusals, `M64Policy11=21,589` draws refused for the
  texture op (DECALALPHA or ADD), which reason 8 used to hide. What
  they draw in Croc is not identified.

Not checked: vico's own eyes in a level, the HUD icons, and Croc past
the title demo.

### The title logo's holes: DECALALPHA and ADD (2026-12-01, 9bf66a9d)

vico, on e4579ff3: "it looks better, but there are still details to
fix", "the title looks like it has holes in it". That run's first grab
(`alpha-key-e4579ff3/title-logo-holes-grab1.png`) shows the menu's 3D
logo with only the first C whole. Its 21,589 refused draws were the
texture op, mask 108h: DX5 DECALALPHA and ADD, which the RV280 path
lacked. 9bf66a9d adds both (LERP 30002D44h; MADD 0010100Ah), the
keyed forms multiplying alpha.

Run on boot 14 (installed by `reboot`; the runner then timed out on the
desktop, but the HAL in the snapshot is 9bf66a9d), Croc two minutes, no
fault: **no draw refused at all** (`M64PolicyLast=0`,
`M64TexOpRefused=0`), `D3dColorKeyDraws=416,456`, 930 texel passes.
Grabs in `decalalpha-9bf66a9d/`: the "Press any key" title with the
logo whole and the sparkles drawn; the 3D logo assembling (fragments
flying in, as Croc animates it); and the 3D logo assembled, every
letter present, with small dark square notches at the foot of the R
and O and one corner of the last C cut. Nothing was refused in that
run, so those are drawn as they are: either texels that match the key
(which correct keying makes transparent too) or depth between the
letter pieces. Not established; no reference frame from other hardware.

vico, on 9bf66a9d: "The title and the orange box still look just as
bad".

### The logo's cuts: the key's alpha test saw the vertex alpha (2026-12-01)

What it was not, measured in turn:

- **Refusals or the core:** none refused, `R3dListCulled=0`, and the
  core's clipper cuts only at the screen edges (`r3d_clip.c`).
- **Depth outside [0, 1]:** the depth census counted 571 vertices below
  0, and a7ae88fe clamped every vertex's depth for the engine. Run on
  boot 17: the same cuts (`zclamp-a7ae88fe/logo-still-cut-zoom.png`).
  Reverted (218e9cd6).

The reference: the same title on the netbook's GMA 950 (Croc in
`C:\Program Files\Fox\Croc`, the 11-29 proxy present but not loaded,
`DDPROXY.LOG` unchanged) draws every letter whole with its gold extruded
sides (`netbook-gma950-reference/`). On the 9200 SE those sides were
missing and the cuts ran along triangle edges
(`decalalpha-9bf66a9d/logo-cut-zoom.png`).

The cause: a keyed draw's alpha test GREATER 0 tested the stage's output
alpha, the texel's times the vertex's for MODULATE and the keyed
DECALALPHA and ADD forms. Faces lit with vertex alpha 0, which changes
nothing with blending off, were discarded whole. 69fadcfe gives a keyed
draw with neither blending nor the application's own alpha test the
texel's alpha alone (blended or tested, the product stays). Run on
boot 18 (HAL `69fadcfe-dirty`, the dirt untracked evidence), Croc two
minutes, no fault, nothing refused: the assembled logo is whole, every
letter with its extruded sides, as on the GMA 950
(`texelalpha-69fadcfe/logo-whole-zoom.png`). That the vertex alpha was
0 is inferred from the fix working, not read from a vertex.

Not checked: the orange crate vico names, in play; the screen after the
intro video not being full screen (vico, 02:19Z).

## Also reported, not investigated

- Gex: Enter the Gecko does not start, with or without its 3D patch. No
  log came with it.
- Earthworm Jim Special Edition (2D): issues to be reported later.
