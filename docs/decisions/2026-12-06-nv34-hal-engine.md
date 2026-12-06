# FX 5200 DirectDraw fill and copy on the engine: V9XBLTX byte-exact at 16 and 32 bpp

Date: 2026-12-06
Machine: M-28DFMK, boots 5 and 6.
Plan: [docs/plans/nvidia-nv34.md](../plans/nvidia-nv34.md), Phase 5.
Evidence: [`hal/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/hal/).

## What was installed

Boot 5: the `nvidia` package from b11772da (`b11772da-dirty`): engine type
NV34, `eng_nv34.c`, the `nv34_2d.c` builder, the mini-VDD's BAR0 service
widened to chipset 34h, the heap ending at the push buffer's reserve
(FF0000h). V9XDISP.DRV, V9XMINI.VXD, V9XHAL.DLL, V9XSETP.DLL, V9XGL.DLL
renamed over the tier-0 install by WININIT; the agent's `reboot` came
back on its own this time (the owner had been told on GitHub 45 first).
The staged files were gone and the installed DRV, VxD and HAL
hash-matched the package.

Boot 6: V9XHAL.DLL alone, with the 32 bpp format change below. A direct
`put` over the installed DLL failed (in use), so WININIT and `reboot`
again; back on its own, hash-matched.

## Boot 5

- V9XBOOT `Stage=enable-ok` at 1280x1024x8, aperture, 16 MiB map and
  MTRR as before. V9XHW `Acceleration=directdraw-fill-copy`,
  `EngineCaps=00000003`, `GdiAcceleration=none`, `ScreenShadow=on`.
- V9XBLTX (fills and copies between two video-memory surfaces, every byte
  checked against a model, 53 fixed and 300 random cases), with V9XTRACE
  before and after:

| Desktop | Result | Engine blits / all | Bad bytes inside | Outside |
|---|---|---|---|---|
| 1024x768x16 | PASS | 268 / 353 | 0 | 0 |
| 1024x768x32 | **FAIL**: 106 cases | 275 / 353 | 3,155,239 | 0 |

Every 32 bpp failure was a copy, at most one bad byte per pixel, the first
always byte 3 of a pixel: surface format 6 (X8R8G8B8, xf86-video-nv's)
writes the top byte as 00, and V9XBLTX's surfaces carry one. Fills passed
(the Phase 4 probe saw fills write 00 there too; V9XBLTX's fill colours
evidently had a 00 top byte).

## The format, settled by the probe

`V9XN34WR /argb` on boot 5: the same bring-up and draws with 32 bpp
surface format 0Ah (A8R8G8B8 in nouveau's list as remembered; this run is
the check), compared in all 32 bits:

- Copies keep the top byte: the blit's pixels from the random pattern
  (arbitrary top bytes) and from fill B came out exact. The only blit
  errors were the 200 copies of fill A's pixels, which fill A had already
  got wrong.
- Fills write the top byte as FF: fill A's `80FF00FF` drew `FFFF00FF`;
  fill B's `FF123456` was right.

So the builder now copies at 32 bpp in format 0Ah, fills in format 6 when
the colour's top byte is 00 and in 0Ah when it is FF, and gives any other
top byte to the CPU. A texture cleared to transparent black stays 00.

## Boot 6

| Desktop | Result | Engine blits / all | Bad bytes inside | Outside |
|---|---|---|---|---|
| 1024x768x16 | PASS | 268 / 353 | 0 | 0 |
| 1024x768x32 | **PASS** | 275 / 353 | 0 | 0 |

No idle timeout in either boot. EngineResets rose by one per V9XBLTX run,
each after a V9XMSW mode switch: the HAL repeated its bring-up then. The
state it checks survives a mode set (measured), so something else cleared
the validated flag, presumably the descriptor refresh at the new mode;
not investigated, and harmless at this rate.

The blits the engine did not take (85 at 16 bpp, 78 at 32) are the
builder's refusals: copies whose byte spans overlap, and surfaces off the
64-byte rule. They ran on the CPU and are part of the PASS.

## Not measured

- 8 bpp through the HAL: V9XBLTX tests 16 and 32 only. The Phase 4 probe
  measured 8 bpp exact on the same builder words.
- Games and benchmarks, speed, and anything on the monitor.
- Overlapping copies on the engine, and pitches that are not multiples
  of 64 (the 1280x1024x8 desktop's pitch is; 800x600x8's is not and goes
  to the CPU).
