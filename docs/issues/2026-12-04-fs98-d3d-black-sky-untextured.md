# Flight Simulator 98 under Direct3D on the HD 4000: black sky, untextured buildings

Date: 2026-12-04. Status: **fixed, merged to main 76221665 (branch `hsw-color-key`), measured
on the reporter's HD 4000 (FS98 drawing through the driver, nothing
refused); the owner's own look at the monitor owed.**

## Seen

Roman (remote help M-P2BQPT, desktop Ivy Bridge HD 4000 `8086:0162`,
`intel-gma` 1.3.0 `98d7ac50`), in `v9x_issues.doc`, 2026-12-04, with two
1024x768 screenshots (the game maximised in a window, since a
full-screen screenshot came out black; he says full screen looks the
same):

- Without 3D acceleration: blue sky with clouds, textured buildings and
  ground.
- With Direct3D acceleration: the sky is black, buildings are flat
  white or grey blocks, the ground is plain green and grey. The cockpit
  panel (2D) is unchanged.

The screenshots are not committed (the owner's); they are in the
session scratchpad only.

## Reading

Every 3D surface lost its texture and the sky did not draw at all.
That fits textures the driver refuses or never receives (a texture
format FS98 asks for that the Gen7 path does not offer, or a texture
upload path it does not take), with the sky drawn as a textured
background. Nothing has been read on the machine yet.

## Next

On M-P2BQPT: run FS98 with Direct3D and read `V9XTRACE.INI`'s texture
refusal counters and `V9XSNAP.INI`, and the texture formats FS98
enumerates. Check whether other engines (GMA 950, Radeon) draw it
correctly.

## Cause found: every keyed-state draw refused (2026-12-04)

On M-P2BQPT with the owner's agreement: `FLTSIM98.CFG` backed up
(`FLTSIM98.V9X` beside it), `[HARDWARE] Direct3D=1`, `Mode=1024x768x16`.
FS98 starts windowed in software (sky correct); Alt+Enter takes it to
full screen. `V9XTRACE.EXE` then, this boot having run FS98 alone
(`Processes=1`, `FLTSIM98.EXE d3d-contexts=25`):

- `M64Policy07=621835`, `BatchesEngineRefused=621835`: every batch
  refused with `V9X_D3D_HSW_REFUSE_KEY` (7), the colour key.
- `D3dTextureCreates=258`, no texture refused for format or shape;
  `D3dColorKeySets=0`: FS98 set no key on any surface through the
  driver.

`d3d_hsw.c` refused any textured draw with D3DRENDERSTATE_
COLORKEYENABLE on, whether or not the texture carries a key. Every
other engine with key support (Evergreen, Carrizo, RS690, RV280, NV50)
acts only when the texture has a source colour key and otherwise draws
as usual. FS98 turns keying on for its scene with unkeyed textures, so
the Gen7 path refused every textured draw: the sky (a textured draw)
was never drawn, leaving the black clear, and buildings and ground lost
their texture passes. (The agent's screenshot of full-screen FS98 came
out correct because, by the counters, it showed a frame from before the
refusals or FS98's software fallback; not settled.)

Fix in the working tree: `v9x_d3d_hsw_key_refused` (d3d_hsw_map.c,
host-tested, the test written first and seen failing) refuses only when
keying is on and a bound texture has `DDRAWISURF_HASCKEYSRCBLT`; both
the one- and two-unit paths use it. A keyed texture under keying is
still refused (the Gen7 kernels have no key test). Gates: build-host,
run-checks. Deployed to M-P2BQPT by run-release-checks (dirty build of
main at cb4a08c2); FS98 rerun owed.

## Measured fixed on M-P2BQPT (2026-12-04)

The working-tree build (`cb4a08c2-dirty`, the change above) installed
by `run-release-checks.ps1 -Machine hd4000p2`: 8 of 8 files hash-checked
after a `reset` (boot 26), and V9XD32 (default, /ddi6, /ddi5), V9XGLP,
V9XGLIDP, V9XR3DP, V9XWPRS and V9XFBCMP pass, no verdict changed from
1.3.0 ([summary](../probe/2026-12-04-fs98-hd4000-m-p2bqpt/release-checks-summary.md)).

Setting `[HARDWARE] Direct3D=1` in the config is not what switches FS98
to Direct3D: Options > Preferences > Display > Display Options >
Hardware Acceleration had "Primary Display Driver" at 640x480x8. The
first snapshot's 25 Direct3D contexts were the owner's own run earlier
that boot. With "Primary Display Driver (Direct3D)" at 1024x768x16 and
Alt+Enter to full screen, FS98 drew through the driver
([V9XSNA7-fixed.INI](../probe/2026-12-04-fs98-hd4000-m-p2bqpt/V9XSNA7-fixed.INI):
`FLTSIM98.EXE d3d-contexts=3`, 5.35 million primitive calls since boot,
64 textures created, refusals still the probes' 9, none from FS98), and
the agent's full-screen capture shows a filtered blue sky with clouds
and textured buildings, the cockpit clock advancing. Against 1.3.0 on
the owner's run ([V9XSNA7-1.3.0-refused.INI](../probe/2026-12-04-fs98-hd4000-m-p2bqpt/V9XSNA7-1.3.0-refused.INI)):
621,835 batches refused for the key.

The same unconditional refusal stood in Gen4's two-unit path
(`d3d_g4.c`); it now uses the same rule (Gen4's one-unit path already
drew unkeyed textures unkeyed and keyed ones through the sampler's
chroma key). Not run on a Gen4.

Still open: a texture with a source key under keying is refused on
Gen7, which has no chroma-key setup; Gen4's sampler chroma key
(REPLACE_BLACK plus the alpha test) is the model if a game needs it.
The owner has been asked to confirm the picture on his monitor.
