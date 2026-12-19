# Cezanne: GTA San Andreas quits after its title screen, before the menu

Date: 2026-12-19. Status: open; cause not found. M-VEYK4N (GitHub issue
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

## Next

Measure before changing: the game's exit code, and the heap's free
space and any refused creations at the moment it quits. If memory runs
out, size the Cezanne's heap from what BAR0 reaches.
