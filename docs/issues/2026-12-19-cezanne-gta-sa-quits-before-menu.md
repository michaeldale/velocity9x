# Cezanne: GTA San Andreas quits after its title screen, before the menu

Date: 2026-12-19. Status: open. The quit stopped once the heap grew
from 16 to 236 MiB (boot 234); the game now hangs at its title screen.
M-VEYK4N (GitHub issue
27, Ryzen 9 5900HX, Cezanne `1002:1638`, Windows 98 SE on ReBIOS),
branch `cezanne-outstanding` (99ed2910, all six ati files, boot 231).

## Reported

The owner, on the boot 227-231 builds: the game starts clean and shows
the NVIDIA logo video; the spray animation that follows plays its sound
but shows no picture and the game waits there; after a key press the
title screen shows, then the game ends before the menu. Earlier builds
did not reach the title screen. No change between boot 230 (HAL only
current) and boot 231 (all six files current).

## Measured (boot 231, the owner's run, 2026-12-19 10:09 UTC)

- `wait-fault` on the game's process: it exited after about 35 s with
  **no fault dialog**. A start by the agent ended after about 3 s, also
  without a dialog (probably not in the foreground; not established).
- `C:\V9XDIAG\V9XTRACE.INI`, which the HAL writes on a fault inside it,
  is from build 8bb3c28e (the boot 214 CP hang), not this run.
- The HAL's D3D logs (`V9XPS.LOG`, `V9XD7.LOG`; both cap their lines a
  boot and append across boots, so this run's share may be cut short):
  the game made its device several times (resets around the videos),
  each with an 800x600 flip chain and six pixel shaders (5Ch-B0h
  bytes), and DXT1 textures of 512x512 and 1024x1024 (FourCC
  31545844h) through the core's TEXBLT (`texblt-cells`), the SW_4KB_S
  path. The last device took about 650 DrawPrimitives2 batches with
  render-target moves (`setrt-moved`). **No refusal or failure is
  logged.** After the last teardown, flip chains alternate 800x600 and
  640x480.
- V9XTRACE.EXE's snapshots before and after are the same apart from
  `EngineCaps`, and every D3D counter in them reads 0 with `EngineType`
  0. The snapshot does not see the Cezanne's driver state. That matches
  the snapshot that was not written on boot 223. A defect of its own.

## Hypotheses, none tested

1. **Video memory.** The ati family has no `read_video_memory` hook,
   so the DirectDraw heap is VBE's 48 MiB, while the carve-out is
   512 MiB (RCC_CONFIG_MEMSIZE, [register probe](../decisions/2026-12-06-cezanne-register-probe.md)).
   GTA SA's stated minimum is a 64 MiB card. BAR0 sits at E0000000h
   with BAR2 at F0000000h, so the CPU can reach at most 256 MiB through
   it; its size was not read (sizing writes config space).
2. A Direct3D call the game treats as fatal returns failure without
   reaching the logs (a creation DirectDraw handles itself, for one).
   The game's exit code was not captured.
3. The spray video: sound without picture points at the video path
   (DirectShow's renderer), which may be unrelated to the exit.

## The heap made 236 MiB (boots 233-234)

Michael chose to enlarge the heap before measuring. The row now maps
the carve-out up to the TMR, which moved from 64 MiB to just below the
CP's window (236-240 MiB). The CPU writes that window through BAR0 at
240 MiB on this card, so BAR0 reaches past 244 MiB and is the full
256 MiB the engine already assumed. The family's 16 MiB mapping had
held the heap to 16 MiB, not VBE's 48: the panel's 48 is VBE's report.

Boot 233: `DpmiMap=0ec00000:ok`, `VddReserve ... vram=247463936`
(236 MiB), SETUP_TMR status 0 at the new place, every firmware load
and the engine's draw, texture and depth checks passed. Boot 234 (the
machine restarted once more in between; the owner was playing):
V9XD32 `Result=PASS` at 32 and 16 bpp, `AvailableTextureMem` 0EA00000h
(234 MiB). V9XD9 run while the owner had GTA open: 123 PASS, 35 FAIL
(Draw among them); run again with nothing else open: **158 PASS, 0
FAIL**.

GTA SA on boot 234, the owner: the game **no longer quits**. It stops
at the title screen, and moving the mouse paints the title black where
the cursor passes: a hang with the cursor still drawn. That fits
memory having been the reason it quit, though the exit itself was never
measured. The hang is the next fault.

## Boots 237-238: a HAL fault at teardown, fixed; the exit is not ours

Boot 237: GTA closed on its own this time, at the title, and the HAL
**faulted as it went**. V9XTRACE.INI showed C0000005 at B04052B5, the
eleventh byte of `v9x_surface_offset`, with EAX the surface whose
DestroySurface had just returned. The stack ran through
V9xD3dContextDestroy into `v9x_d3d_refresh_target`. The runtime had
destroyed the context's render target, a render-target texture the
title is drawn through (`setrt-moved` 831D8418), before the context.
Fixed in d7eb7cae: DestroySurface clears any context's target or Z
buffer naming the surface.

Also found: the V9XTRACE.EXE installed in SYSTEM was from 2026-12-03
and answered `Error=abi-mismatch`, and the V9XSNAP.INI read until then
was a file from 2026-12-01 (V9XTRACE rotates V9XSNA1-7 and names the
newest in V9XSNAL.TXT). The snapshots' "every counter 0" was the stale
tool and file, not the driver. The current V9XTRACE.EXE went in with
the fix.

Boot 238 (d7eb7cae HAL and V9XTRACE.EXE): GTA ran 22 s and closed,
**with no fault**; V9XTRACE.INI still holds boot 237's. The snapshot
after it: 2 contexts created and destroyed, 652 flips, none declined or
still drawing, no engine timeouts, no texture or surface refusals.
`Dp2RefusedBuffers` 8 is answered DD_OK with nothing drawn, so it is no
error to the game. Nothing the driver answers tells the game to stop.
The decision is made above the driver (the D3D9 runtime or the game),
where the HAL's logs do not reach. A D3D9 call trace from the game's
process would show the failing call; the owner says the game runs under
SoftGPU in QEMU.
