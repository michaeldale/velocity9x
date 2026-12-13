# Riva 128: the owner's game notes on 0.59.0

Date: 2026-11-21

Machine: M-7V636C (Mac's RIVA 128ZX, `12D2:0018`, Pentium II 333, Intel
AL440LX, 256 MB, Windows 98 first edition). Status: open, nothing
measured.

Source: the owner's text file `C:\WINDOWS\Desktop\V9x Riva 128 Driver
Notes.txt` (1491 bytes, dated 2026-11-20 inside), read over the relay
with `v9xctl cat` on 2026-11-21. The owner announced it in chat at
2026-11-21 06:02Z.

Not checked: the installed build. The notes say 0.59.0; `C:\WINDOWS\
V9XHW.INI` was not at that path, and no other file was read. Desktop
mode, colour depth and each game's settings during the owner's runs are
not known. Every line below is the owner's observation by eye, not a
capture or a counter.

## What the owner reported

Desktop

- Dragging windows: the refresh is very low and the window is often
  drawn over its old position briefly, leaving a trail.

Direct3D

- Final Fantasy VII: very low framerate in game and in full-screen
  videos. 2D backgrounds black, except for some layers, occasionally.
- Thief: The Dark Project: lightmaps wrong. Many seams between
  polygons, which the owner says NVIDIA's own driver shows too.
- Thief II: The Metal Age: lightmaps wrong. The skybox draws on top of
  the terrain.
- Half-Life: very low framerate. Renders correctly apart from seams
  between polygons.
- Unreal Tournament (Direct3D): very low framerate, lightmaps not
  working properly, menus look oddly low resolution.
- Jedi Knight: Dark Forces II: the mouse disappears in menus. Movies
  render correctly at full speed; in game renders correctly.
- Total Annihilation: Kingdoms: `ChooseRenderer.exe` offers Direct3D
  only on the Voodoo. NVIDIA's own driver was not offered either; the
  owner believes this is because the game is DirectX 6.

OpenGL

- GLQuake: very low framerate, lightmaps not working.
- Quake II: very low framerate. Renders correctly apart from seams
  between polygons.
- Homeworld: menus in OpenGL mode are very slow and slightly corrupted.
  The owner could not navigate far enough to test in game.
- Unreal Tournament (OpenGL): displays grey only.

## What the records already say

- Thief ran here on boot 36 (2026-11-04, f6ab7dd3) with 719k draws and
  none refused
  ([decision](../decisions/2026-11-04-riva128-thief.md)). A draw count
  does not judge lightmaps; that run does not dispute the owner.
- Half-Life c1a0 ran windowed on boots 27 and 44 with no refusals at
  the end ([decision](../decisions/2026-11-04-riva128-half-life-d3d.md)).
  Framerate was not measured.
- Unreal Tournament Direct3D: ONE/INVSRCCOLOR is drawn as an add, an
  approximation chosen on 2026-11-04, and ONE/SRCALPHA was refused
  ([decision](../decisions/2026-11-04-riva128-unreal-tournament.md)).
  Either could be the lightmap fault there. Not tested.
- 16 bpp GDI acceleration is off on this chip
  ([decision](../decisions/2026-11-07-riva128-16bpp-2d-bit15-visible.md)),
  so a 16 bpp desktop draws window moves on the CPU. That fits the slow
  drag; it does not explain a trail. The owner's desktop depth is not
  known.
- Final Fantasy VII, GLQuake, Homeworld, Jedi Knight and TA: Kingdoms
  have no earlier run on this card.

## Hypotheses, none tested

- The lightmap faults in Thief, Thief II, GLQuake and Unreal Tournament
  share a cause: a blend the NV3 engine has no exact form for (the
  modulate blends DESTCOLOR/ZERO and DESTCOLOR/SRCCOLOR are the usual
  lightmap passes), drawn as something else or refused.
- The seams are the chip's, since the owner sees them on NVIDIA's
  driver in Thief. The HAL floors the vertex fraction
  ([decision](../decisions/2026-11-03-riva128-d3d-state.md)).
- The Thief II skybox is a depth state the HAL maps wrongly (a draw
  with Z writes or the compare off).
- The Unreal Tournament OpenGL grey screen and the Homeworld menus are
  the ICD on the NV3 render interface, which still refuses a write mask
  other than RGB and CPU texture levels
  ([issue](2026-11-07-riva128-render-interface-has-no-engine.md)).

## Next

Per title, a windowed run with V9XTRACE snapshots before and after,
reading the refusal counters and the blend pairs the game sent. Thief
(boot 36 recipe) and GLQuake first, since each shows the lightmap fault
alone. Read the installed build's identity before the first run.

## 1.0 re-read, 2026-11-26

Stays open for 1.0 and is named in the README's known issues. The RIVA
128ZX is Experimental for 1.0 (decision 3); the README's RIVA 128ZX
entry links this record.

## 2026-12-13: the owner's 1.7.0 notes, and the driver's counters

The owner added a 2026-12-12 section to the same desktop file (now 3062
bytes, read over the relay on 2026-12-13) and posted two videos: window
drags leaving a stuttering trail, and Thief's lightmaps that "from certain
angles" look as if a fullbright frame is shown, which none of the game's
screenshots catch.

Installed, read from the snapshot below: V9XDISP, V9XMINI, V9XHAL and
V9XGL of `f9bda92c`, the 1.7.0 release-check build (the release's code),
put there by run-release-checks on 2026-12-12; the owner calls it 1.7.0.

### What changed against the 0.59.0 notes, by the owner's eye

- Unchanged: window drags leave a trail (now "still feels a little off");
  lightmaps wrong in Thief, Thief II, Quake and Unreal Tournament; FF7's
  2D backgrounds black; low framerates (Half-Life 4-8 fps, Direct3D and
  OpenGL, with stuttering audio).
- Better: Thief II's skybox no longer draws over the terrain.
- New or not reported before: Thief crashes shortly after entering the
  game and its videos do not play; FF7's full-screen videos very slow;
  Unreal Tournament's OpenGL shows black (was grey); Homeworld's OpenGL
  menus corrupted and Direct3D not offered; Jedi Knight's cursor gone
  after a level loads; Quake II renders right but slowly.

### The driver's counters for that session

A V9XTRACE snapshot taken read-only on 2026-12-13 (boot 2026-12-12
02:02, uptime 16.4 h) covers the owner's session: FF7.EXE (2 Direct3D
contexts), THIEF.EXE (3) and THIEF2.EXE (2) after the release probes.
Desktop 800x600x16.

| Counter | Value |
|---|---:|
| `FlipHandled` / `FlipDeclined` | 6077 / 0 |
| `FlipStillDrawing` | 362675 |
| `DrawsIntoPresented` | 17040 |
| `BltFlipWaited` / `LockFlipWaited` | 1134 / 4670 |
| `EngineResets` | 24 |
| `EngineIdleTimeouts` | 0 |
| `BatchesEngineRefused` | 7809 |
| `TrianglesDeclined` | 0 |
| refused for a colour key (`M64Policy17`, `V9X_D3D_NV3_REFUSE_KEY`) | 8097 |
| refused for the blend (`M64Policy07`, `REFUSE_BLEND`) | 621 |
| refused for a texture op (`M64Policy04`; op 8, ADDSIGNED, in `M64TexOpRefused` 100h) | 1 |
| `D3dBlendLastPair`: the last blend refused | 00020006h: ONE, INVSRCALPHA |
| `WatchFaultCode` / `Address` / `Module` | C0000005 / 00C4DCD6 / 00B00000, about 6 s after THIEF.EXE started |

Readings, none confirmed:

- `DrawsIntoPresented` counts draws into the buffer being scanned out;
  17,040 of them fit the owner's "another frame" that a screenshot (which
  reads the finished buffer) never shows.
- 24 engine resets in one session are new information: no release probe
  run on this card has reported any. Which call reset it is not recorded.
  **Corrected the same day:** on this chip `EngineResets` is not hang
  recovery. `eng_nv3.c` counts a "reset" each time it brings the engine
  up again because its state no longer holds (`v9x_nv3_state_holds`:
  RAMIN's marks and PFB, which follows the mode's width and depth), so
  every mode change adds one. Every release check since 1.4.0 recorded
  6 for 9 mode sets (`EnableCount`); this session 24 for 63, the games
  changing modes. `EngineIdleTimeouts` is 0: no hang.
- The engine refused 7,809 batches (`d3d_nv3.c` counts the reason of
  each refused draw: 8,097 for a colour key, 621 for the blend, 1 for a
  texture op, the counts being per draw, not per batch). Colour-keyed
  draws refused would fit FF7's backgrounds drawn black except some
  layers, and a refused lightmap or overlay pass the wrong look in Thief
  and Unreal Tournament. Which game sent which refusal is not split out.
  The last blend refused, ONE / INVSRCALPHA, is premultiplied alpha.
- The fault's module at 00B00000 is not V9XHAL (B0400000); naming it
  needs the module list at the time of the crash.

### Also found: reports from this machine fail

`C:\WINDOWS\SYSTEM\V9XTRACE.EXE` here is 0.59.0's (6899f1cd): its snapshot
says `abi-mismatch` against the f9bda92c driver, so a report the owner
sends carries no counters. run-release-checks installed eight files and
never V9XTRACE; the snapshot above used the matching copy in `C:\V9XREL`.
The runner now installs V9XTRACE.EXE with the others.

### Next

A windowed Thief run with snapshots before and after, the refused blend
pairs counted, and the engine reset's caller recorded; the module list at
Thief's fault. Nothing changed on the machine for this section: one
V9XTRACE run, the notes file read.

### 2026-12-13, later: reading the three findings against the code

- **Colour keys.** `v9x_d3d_nv3_key` (`d3d_nv3.c`) refuses a keyed draw
  when no single texel value keys what Direct3D keys: the chip compares
  all 16 bits of a texel, alpha included, and Direct3D the colour alone.
  So a keyed A4R4G4B4 texture whose alphas are not all F, or an A1R5G5B5
  one with mixed alpha bits under any blend but source alpha, is refused.
  Which formats and alpha mixes FF7 and Thief send is not counted.
- **Engine resets: not hangs.** See the correction above.
- **Draws into the presented buffer.** The core re-reads the target's
  address before every draw (`v9x_d3d_refresh_target`, the 2026-09-03
  Final Reality fix), so the old stale-binding cause should not apply.
  The chain was triple-buffered at 640x480x16 (pages 0, 96000h, 12C000h).
  The snapshot's 32-record present ring (sequences 212-223) shows every
  flip accepted, completed in order, and each frame's draw aimed at the
  next back page, never the presented one, so the 17,040 lie earlier in
  the session than the ring reaches. Probe-only runs on this card have
  always recorded 0 (every release check since 1.4.0).

### Next, measured

On M-7V636C (`C:\Games\Thief`, `Thief2`, `Final Fantasy VII`): one game
at a time, a V9XTRACE snapshot before and after, so each game's draws
into the presented buffer and refusals are its own; and a measurement
build that counts keyed refusals by texture format and alpha state.

### 2026-12-13, later: Thief run on the machine, not reproduced

Thief 1.33 (`C:\Games\Thief\Thief.exe`, the folder also holds DDFix:
`ddfix.dll`, `Thief.DDFix.exe`; which one the owner starts is not known)
driven over the relay on the same boot and driver (f9bda92c): New Game,
Start Training, Continue, by the button rectangles in the game's own
`INTRFACE.CRF` (`MAINR.BIN`, `NEWGAMER.BIN`, `LOADINGR.BIN`), then the
arrow keys to turn and walk; the mouse (DirectInput) did not take the
agent's relative moves. 640x480x16, hardware Direct3D, triple-buffered.
About five minutes in the training mission, then Thief was killed and
the desktop restored (800x600). Snapshots before and after:
[riva128-thief-run-2026-12-13/](../probe/riva128-thief-run-2026-12-13/)
(with the owner's notes file).

| Counter | before | after |
|---|---:|---:|
| `FlipHandled` | 6077 | 40475 |
| `Dp2Triangles` | 4,790,648 | 15,943,043 |
| `DrawsIntoPresented` | 17040 | 17040 |
| refusals (`BatchesEngineRefused`; key, blend, texture op) | 7809; 8097, 621, 1 | unchanged |
| `EngineResets` | 24 | 25 (the mode change back to the desktop) |
| `EngineIdleTimeouts` | 0 | 0 |
| fault | the owner's, tick 55221338 | none new |

- No crash, no draw into the presented buffer, no refusal, no hang.
- Thief's own F10 screenshot and 14 driver frame grabs taken at the flip
  (V9XTRACE `-grab`) show the lightmaps right; the grabs are game frames
  and are not committed.
- So in this mission, with this exe, at these views, none of the three
  appears. The owner's 17,040 draws into the presented buffer and the
  refusals came from his own session: FF7, Thief and Thief II in some
  order, perhaps through DDFix. The flash he filmed is not reproduced.

Next: ask the owner which executable and mission show the flash (and
whether DDFix is in use), or run Thief II and FF7 the same way; the
per-format key-refusal counter still stands.
