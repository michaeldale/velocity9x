# GeForce GT 630 (GF108): DirectX 9's vertices, clip planes, float formats and queries

Date: 2027-01-01. M-5F8HGW, DirectX 9.0c, boot 9. Slice 4 of
[the plan](../plans/nvidia-gf108-directx9.md); its gate is met. Evidence:
[`docs/probe/gf108-directx9-vertices-2027-01-01/`](../probe/gf108-directx9-vertices-2027-01-01/).

**All of it is right at the first try.** DirectX 9 programs are told pixel and vertex shaders
2.0, and nothing but shaders 3.0 is left out. The table with DirectX 7 and 8 alone is gone,
and the steps with it.

| Test, boot 9 | Result |
|---|---|
| V9XD9 | pass, 285 rows (241 on boot 8): float textures and targets, six formats each; occlusion and event queries; clip planes |
| V9XD9 /hwvs | 96 rows, none wrong: 1.1 and 2.0 vertex shaders, fixed function, fog, culling, buffers, texture generation, and the ten types of `HwvsTypes` |
| V9XD32 /bpp16, /bpp32 /z24 | 46 verdicts each, all as on boot 5 |
| V9XGLP, V9XGLIDP | pass |
| 3DMark 2001 SE, 1024x768x32, vsync on | 5781; 5697 on boot 8, 5588 on boot 5; one run each |

Before the boot, what Mesa's screen sends at its start was compared by script with what we
send and with the engine's start list, since the fault of boot 7 was of that kind. Nothing
else was found that this step could meet.

Boot 9 ran the table with the steps still in it. The driver pushed has them taken out, and
its module is the same code by disassembly; the RTX 3080's is as well.

## Point sprites

3DMark's figure stays at 0.5 MSprites/s, from 0.9 before slice 3: not the processor's
vertices, as supposed there. [Filed](../issues/2027-01-01-gt630-dx8-point-sprites-slower.md).

## A test that starves

`gf108_engine_test.c` failed once in this work and passes alone every time. Twelve copies at
once fail eleven times. The driver's waits count polls, memory answers a poll at once, and
the thread that is the chip does not get its turn. A poll of the card is a bus read. Run it
on a machine that is not busy.

## Not shown

A DirectX 9 game or benchmark, which is slice 5. Frames were judged by single pixels.
