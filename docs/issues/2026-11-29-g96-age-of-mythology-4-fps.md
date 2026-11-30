# GeForce 9500 GT: Age of Mythology runs at about 4 fps, one engine drain per batch

Date: 2026-11-29. Reporter: Avon (M-Z2T02D, report V9X-5CDHR1, and chat
2026-11-28: "age of mythology is buggy", "can't play the game but intel
hd2500 it worked", "games don't work well dx8 games"). Card: GeForce
9500 GT (G96, `10DE:0640`). Build: 1.1.0 (`381bbe57`), all four driver
files stamped so in the snapshot. Game: Age of Mythology, retail, D3D8,
1024x768x16 (its own setting). Status: the sea fixed on branch
`aom-water` and run on the card (2026-12-01, below); the owner has not
seen it.
Evidence: [m-z2t02d-aom-2026-11-29/](../probe/m-z2t02d-aom-2026-11-29/).

## What was measured

Three runs, agent driven, on the reporter's machine (boot 36):

1. Started with `exec -Detach`. The intro movie played, the main menu
   rendered (frame grab, `grab-menu.png`), then AoM exited by itself.
   The mouse input before the exit went to Program Manager, not the
   game, so this run cannot tell a fault from a loss of focus. No fault
   capture was written (`V9XTRACE.INI` is still the 2026-11-28 11:02
   3DMark 2000 file from the `c5540178-dirty` profiling build, which was
   also the one attached to V9X-5CDHR1, so that report's fault is not
   AoM's). The trace ring ends in an orderly teardown: last flip,
   `FlipToGDISurface`, 473 `DestroySurface`, `D3dContextDestroy`, the
   same tail as the reporter's own snapshot.
2. Started again and given the focus with `input -Window`
   (`run2.log`): it stayed up for the 8 minutes watched, with no exit.
   Flips rose by about 200 every 47 s on the menu: **about 4 fps**.
   AoM's own log (`RTS3banglog.txt` on the guest) reported "Game
   startup complete (127.48 sec)".
3. Under V9XPROF for about 4 minutes, focused, on the menu
   (`profile-report.txt`, from 150 s on, after startup; resolved
   against the 1.1.0 HAL map, the DLL is byte-size identical):

   | Where | Share of samples |
   |---|---|
   | V9XHAL.DLL | 52.4% |
   | one instruction, `b041501f`, the MMIO load in `v9x_nv50_read32` (eng_nv50.c; the map names it `nv3_2d!v9x_nv3_build_copy_`, the previous public) | 26.3% |
   | WINMM.DLL | 30.2% |
   | AOM.EXE | 6.1% |
   | D3D8.DLL | 5.5% |

From the run-1 snapshot (`V9XSNA7-after-run1.ini`), 864 frames:
23,717 DrawPrimitives2 calls, 14.2 million triangles, 122,259 render
states and 564,494 stage states, and **133,024 settle flushes**, about
154 per frame. Nothing was refused (`Dp2Undrawn=0`, `Dp2Refused*=0`,
`Nv50PoolRefused=0`).

## The reading

A settle flush (`v9x_d3d_dp2_settle`, d3d_core.c) draws the pending
triangles when a state change leaves the context different. Each such
batch starts with `v9x_nv50_3d_begin`, which calls
`v9x_nv50_drain(1)`: the CPU spins on PFIFO IB GET/PUT, DMA GET/PUT and
PGRAPH status until the previous batch has finished. With about 154
batches a frame the CPU and GPU never overlap, and the polling is the
26% read. 3DMark 2001 SE, with fewer and larger batches, scores 2077 on
the same build, so this is a per-batch cost, not a slow engine. The
HD 2500 the reporter compared with is a different driver path.

The share in WINMM.DLL is not explained; AoM's main thread may call the
timer between frames. Not looked at.

This is the cost the push-ring attempt
([2026-11-28-nvidia-push-ring-not-shipped.md](../decisions/2026-11-28-nvidia-push-ring-not-shipped.md))
aimed at; that branch was judged on 3DMark 2001 SE alone, where it did
not help. AoM, with many small batches, is the case it was meant for and
was never run on it.

## Also seen, not explained

- **A striped band** of green and yellow vertical stripes over the top
  ~15 rows of the 1024x768 frame (`grab-top.png`), in the first menu
  grab only; later grabs of the same menu do not have it.
- **The sea is flat grey** with light streaks (`grab-sea.png`) where the
  AoM main menu shows water. Not compared against a reference frame
  from another card; likely wrong.

  The reporter's own complaint is this, not a crash or the speed
  (chat 2026-11-28, read 2026-11-29: "it did not crash", "what is
  draws is wrong", later "its better now but water still does not
  draw properly"; the HD 2500 drew it right). Their issue 30
  screenshot, `aomtesthigh.png` in the evidence folder, shows the same
  grey sea at AoM's high settings. The water is the defect to fix
  first; the frame rate second.

## The water: a candidate from the snapshot (2026-11-29, offline)

The run-1 snapshot holds `M64Policy13=33345` and `M64PolicyLast=13`:
the GeForce path refused 33,345 draws, every one for reason 13,
`V9X_D3D_NV50_REFUSE_TEXTURE_FILTER` (`d3d_nv50_map.h`; the nv50 path
counts its refusals in the Mach64's array). A refused draw is not drawn.
`Dp2Stage0Approximated=66690` is twice that, which may be the same
draws; not established.

Read from the code, where a filter can be refused: the fixed-function
stages fold MAGFILTER to `D3DFILTER_NEAREST` or `LINEAR` as they store it
(`d3d_core.c`), but the pixel shader path's `v9x_d3d_ps_texture` copied
the stage's raw DirectX 8 `MAGFILTER` into the draw. DirectX 8 numbers
it NONE 0, POINT 1, LINEAR 2, ANISOTROPIC 3; the draw's field is
DirectX 5's numbering, where 3 is `MIPNEAREST`. `v9x_d3d_nv50_filter`
refuses a mip filter for magnification, and any value outside 1-6 (NONE
included). Haswell's sampler mapping (`v9x_d3d_hsw_filter`) refuses
nothing and reads 3 as nearest, which fits the HD 2500 drawing the sea.
AoM calls CREATEPIXELSHADER and SETPIXELSHADER (`V9XD7.LOG`; the
owner's own copy, from their run, is `V9XD7-owner.LOG` in the evidence
folder, with their 1.1.0 3DMark and Monster Truck Madness 2 screenshots), so it does
draw through shaders; that the sea is the refused draws, and which
MAGFILTER value it sets, is **not measured**. `V9XPS.LOG` on the guest
(1.28 MB, written during run 1) was not pulled and may say.

Candidate fix on branch `nv50-ps-mag-filter`: `v9x_d3d_ps_mag_filter`
folds the shader stage's value as the fixed-function stages do, with a
host test written first and seen failing (NONE and ANISOTROPIC). It
changes every engine's shader draws: on Haswell, ANISOTROPIC now
magnifies linear instead of nearest.

## The two branches, run (2026-11-29, recorded on `nv50-ps-mag-filter` d99ec07c)

On M-KCC008 (the same machine after a Windows reinstall), 7 minutes of
AoM's menu each: released 1.1.0 flips about 28.5 a second, not 4 (the 4
above was the first, unfocused run); the shader MAGFILTER fold (1baef674)
29.7, with `M64Policy13` falling from 281,549 to 0; `nvidia-push-ring`
hangs AoM before its first flip, twice. The sea stayed flat grey-white
with the fold. Neither branch is on main.

## Main (deda3876), 2026-11-30

[`m-kcc008-aom-main-2026-11-30/`](../probe/m-kcc008-aom-main-2026-11-30/):
the menu with six fresh grabs (old grab files deleted first,
`GrabWritten=6`). The sea is flat grey-white
(`grab3-menu-sea.png`); `M64Policy13=24,835` (main has no fold);
`D3dColorKeySets=2`, no keyed draws. `V9XPS.LOG`: 144 refused shader
draws logged (all reason 13); cube maps created and sampled, mostly on
stage 3 from three 256x256 cubes.

So the refused draws are not the sea: with them all drawn (the fold) it
is unchanged. The water is drawn, wrongly. Which pass draws it is not
identified; the cube maps sampled on stage 3 are a candidate, not
shown.

**Correction (2026-12-01):** the cube, `texm3x3vspec` and Q8W8V8U8 lines
above are not AoM's. `V9XPS.LOG` has a 6,000-line budget held in HAL
statics until a reboot; that run's snapshot dates the file 11-30 17:43,
before AoM started at 23:10, and the release probes run after an
install spend most of the budget. The shader in it is 3DMark 2001 SE
Nature's water. AoM's menu draws no pixel shader and no cube map.

## The sea found and drawn (2026-12-01)

[`m-kcc008-aom-stage-census-2026-12-01/`](../probe/m-kcc008-aom-stage-census-2026-12-01/),
each run on a restart after the install so the log is AoM's alone.

A stage census (a diagnostic build, `7a643b36`, not for main) logged
each distinct DDI 8 fixed-function stage setup and its draw count. Of
six, two ran 41,825 draws each, the sea's two passes:

| | Stage 0 | Stage 1 | Stage 2 | Path |
|---|---|---|---|---|
| A | SELECTARG1 texture | BLENDFACTORALPHA texture, current | MODULATE current, diffuse | units |
| B | DOTPRODUCT3 texture, specular | MODULATE current, tfactor | off | stages' program |

The units have no op for BLENDFACTORALPHA (`v9x_d3d_state_stage_color`),
so pass A's pair was refused and stage 0 drew alone: one water texel,
unblended and unlit. Pass B is the one whose 25,000 draws main refused
for the texture filter.

The fix (branch `aom-water`): `v9x_d3d_ps_fixed` writes BLENDFACTORALPHA
as `lrp` with the factor's alpha replicated, and `v9x_d3d_ps_fixed_needs`
sends a setup with it to the program; with it the MAGFILTER fold
(1baef674). Census on boot 18; run as `fc85ff56` (the fix, the fold and
the census) on boot 20: pass A through the program, nothing refused (`M64Policy13=0`, no
dropped shader draws), and the lighthouse bay, grey-white on the census
build (`census-7a643b36/grab5.png`), is blue water with surf
(`fix-fc85ff56/grab3.png`, `grab5.png`). The snowy bay was not on screen
in that run.

## To do

- The owner's eyes on the sea in a game, and the snowy menu scene.
- The striped band, if it shows again.
- The frame rate (28-30 fps on the menu) is no longer the complaint;
  batching across settle flushes stays an idea, not a task.
