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
