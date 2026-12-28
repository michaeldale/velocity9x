# RTX 3080 3D, Step 4: the driver starts the graphics engine

Date: 2026-12-28

Status: **the installed driver started the engine at the first Direct3D use,
first time, in 2.0 seconds. It kept drawing through 26 checks and the mode
changes between them, and started again after a restart.** Step 4 of
[the 3D plan](../plans/nvidia-ga102-3d.md). Not closed: a full-screen DOS box
has not been tried, and the gate is a week of the owner's normal use.
Nothing draws with the engine but the checks; games get no 3D from it.

Machine: M-Y594FB, `10DE:2216`, Windows 98 SE, build `c518981e` of the
`nvidia` family, boots 35 and 36, `Direct3D=2` set for the test. Logs are in
[the probe folder](../probe/ga102-3d-start-2026-12-28/).

## Measured

| Case | Boot | Result |
|---|---|---|
| No files in `V9XGA102` | 35 | `MissingFile=scrubber.bin`, `Result=no-files`; Direct3D and 2D as before |
| `sig.bin` with one bit changed | 35 | `WrongFile=sig.bin`, `Result=no-files` |
| All twelve right, no restart in between | 35 | `Result=running` in 7D5h ms (2,005) |
| Seven more contexts at 640x480x32 and one at 1920x1080x32 | 35 | 8 of 8 `draws` |
| Then `V9XMSW /cycle:6` (640x480 and 800x600), back to 1920x1080, `V9XD32` at 16 and 32 bpp | 35 | 18 of 18 more `draws` |
| `reset` with the engine running | 36 | back at the desktop with the network, `Result=running` in 7D3h ms, 8 of 8 `draws` |

A check draws one rectangle with the 2D class and one with the 3D class in
spare memory and compares every pixel.

`V9XD32` ran before the start (CPU Direct3D, with the copy engine for
DirectDraw), with it, and after the mode changes. The three reports agree on
every line but times, stage lines, request echoes and handles; after the
restart five surface addresses differ as well. So the driver's copy channel
and the graphics channel can both exist and work in turn. They were never
busy at once: the driver lets its copies finish first.

`V9XGA102.TXT`, the copy engine's fault log, was not written.

`V9XMSW /depth` fails on this PC with `ChangeResult=-2`, a mode that does
not exist: it asks for 1920x1080 at 8 bpp. It says nothing about the engine.

## Not measured

- **A full-screen DOS box.** We start no DOS programs on this PC through the
  agent; the owner has been asked in chat.
- A normal Windows restart or shutdown with the engine running. `reset` was
  used, as always on this PC.
- A failed start on the card. Refusals and timeouts are the model's 29
  faults only.
- Heat and power with the engine left running.

## What is left on the owner's PC

The driver above, the twelve files in `C:\WINDOWS\V9XGA102`, and
`Direct3D=2` in `SYSTEM.INI`. With that, games that use Direct3D are drawn by
our CPU renderer rather than Windows' own. Without it the driver never sees
Direct3D here and the engine never starts, so the week's use would test
nothing. The driver and `SYSTEM.INI` from before are saved on our side.
