# Carrizo framebuffer alpha: V9XD9's Alpha9 passes, 3DMark03's warning gone

Date: 2026-12-20. Step 3 of
[ati-carrizo-dx9-3dmark03.md](../plans/ati-carrizo-dx9-3dmark03.md).
Machine: HP t630 W9QI1ED7, Radeon R7E `1002:9874`, desktop 1920x1080x16.
Before: [step 2](2026-12-19-carrizo-pixel-shaders-ddi8.md) (V9XD9 PASS
at PS 2.0, Alpha9 `SKIP-NOT-CLAIMED`).

## What changed

The Carrizo's limits claim `alpha_targets`, as the Oland's do. An
A8R8G8B8 target keeps its alpha writes (CB_TARGET_MASK bit 3) and the
DESTALPHA and INVDESTALPHA factors read them (`d3d_vi_map.c`). Neither
path checks the GFX level.

## Run: 265ff177, boot 10

Clean build, installed by the release runner (9 of 9 files, `reset` 9 to
10).

- V9XD9 **`Result=PASS`**, 120 PASS rows, no FAIL. Alpha9 made its
  device (`CreateDeviceHr=0`); `Alpha9Clear` `40FF0000`, `Alpha9Draw`
  `80FFFFFF`, `Alpha9Blend` `70BF4000`, all PASS. Still not claimed:
  Stencil9, Volume9, the eight Sm3 rows; PoolZ9 `SKIP-NO-DEVICE`.
- V9XD32 `Result=PASS` at 32 and 16 bpp, T19 PASS, T12 `FF`.
- V9XGLP PASS, V9XGLIDP PASS, V9XR3DP COMPLETE, V9XWPRS PASS
  (`CounterHz=1193180`), V9XFBCMP PASS.

## 3DMark03

Started by the agent (`-Detach`) on the 16 bpp desktop and stepped
through by clicking OK. Its warnings, in order:

1. no cube textures
2. no compressed textures (DXT1 and DXT3)
3. no stencil buffer
4. "Your system cannot run any game test of 3DMark03"

The multitexture warning went with step 1 and the framebuffer alpha
warning with this step. Then 3DMark03 reached its main menu (every test
"Not Supported", score N/A) and was closed from it. **"Timer hardware
not found" did not appear on this boot**, where it ended the 1.9.0 run
on boot 5. QPF read 1193180 Hz on both boots, so the timer fault stays
intermittent and unexplained, as on the R7 250 and the 4570.

## Files

[`../probe/t630-carrizo-step3-265ff177-2026-12-20/`](../probe/t630-carrizo-step3-265ff177-2026-12-20/):
the release runner's output, V9XD9.TXT, and screenshots of the three
warnings, the no-game-test notice and the menu.

## Not covered

- No 3DMark03 test ran: every one needs cubes, DXT or stencil.
- Mullins (M-JJN1ZZ) is unchanged and unrun.
