# FX 5200 2D engine: xf86-video-nv's bring-up runs, fills and blits exact

Date: 2026-12-06
Machine: M-28DFMK, boot 4, the tier-0 `nvidia` package (`f179d768-dirty`
with the `nv34` row), desktop 1280x1024x8.
Plan: [docs/plans/nvidia-nv34.md](../plans/nvidia-nv34.md), Phase 4.
Tool: `V9XN34WR.EXE` with `N34WR.VXD`, build `61f41fcf-dirty` (source as
committed in dc3881da). Evidence:
[`V9XN34WR-first.INI`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/V9XN34WR-first.INI),
[`V9XN34WR-all.INI`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/V9XN34WR-all.INI).

## What ran

The first writes to this card's engine. Each run is one op list:

1. Read PMC_ENABLE, PFIFO_RAMHT, PGRAPH STATUS.
2. Save a 64 KiB scratch window of video memory 8 MiB in and fill it with
   a known pattern.
3. xf86-video-nv's NVLoadStateExt engine half for `NV_ARCH_30` (nv_hw.c,
   commit 8234bcee), in its order: PMC (interrupts off, the
   PFIFO/PGRAPH toggle), the eight PFB tile regions off, RAMHT entries
   80000010h-17h and the objects at instance 12000h-1209Ch (a DMA object
   over all 128 MiB, surfaces 62h, ROP 43h, pattern 44h, clip 19h, line
   5Ch, blit 9Fh, GDI rectangle 4Ah, image-from-CPU 77h, the push
   buffer's DMA object), PGRAPH for NV30, PGRAPH's tile and PFB_CONFIG
   copies, PFIFO channel 0 in DMA mode. Its PTIMER writes are left out
   (wrong offsets in the source; the plan says why). No CRTC, PLL or
   PRAMDAC register.
4. A push buffer at video memory 7FE0000h (top 128 KiB): eight zero
   dwords, the eight subchannel binds, surface format and pitch 1024 at
   the scratch window, pattern/rectangle/line formats, a solid pattern,
   ROP CCh, clipping off, then the draws; PUT.
5. Wait for GET = PUT, then PGRAPH STATUS = 0.
6. Read the window and the interrupt registers back; restore the window.

Two invocations: no switch (8 bpp, fill A only), then `/all` (8, 16 and
32 bpp, each with fill A 40x5 at (8,2), fill B 20x5 at (60,2) and a blit
80x7 from (4,1) to (120,1) whose source covers both fills). The machine
stayed up and the desktop was untouched throughout.

## Results

Every run: all ops executed, no timeout, no interrupt pending in PMC,
PFIFO or PGRAPH (NSTATUS, NSOURCE 0), GET equal to PUT (C8h for the first
run's 50 dwords, ECh for `/all`'s 59), PGRAPH idle within 5-16 reads,
CACHE1_PUSH1 `00000100` (channel 0, DMA).

| Run | Fill A | Fill B | Blit | Outside | Masked to the colour bits |
|---|---|---|---|---|---|
| 8 bpp, fill A only | 0 bad | — | — | 0 | 0 |
| 8 bpp | 0 | 0 | 0 | 0 | 0 |
| 16 bpp, R5G6B5 (surface format 4) | 0 | 0 | 0 | 0 | 0 |
| 32 bpp, X8R8G8B8 (surface format 6) | 0 | 100 | 357 | 0 | **0** |

- **8 and 16 bpp are exact.** 16 bpp draws R5G6B5 natively, which is
  what this BIOS's 16 bpp modes scan out: none of the RIVA 128's 5:5:5
  problem.
- **32 bpp writes the top byte as 0.** Fill B's `FF123456` lands as
  `00123456`; the blit writes 0 into the top byte of every pixel it
  copies (`C3AF3BC3` as `00AF3BC3`). Fill A's `00FF00FF` already had a
  zero top byte. The 24 colour bits are exact everywhere. That is the
  X8 format doing its job, and right for an x8r8g8b8 desktop; a surface
  whose alpha byte matters (a DirectDraw ARGB texture) needs the A8R8G8B8
  surface format, which was not tried.
- PMC_ENABLE read `07110111` before the first run (PFIFO on, PGRAPH off,
  as under VBE) and `17111113` before `/all`: the first run's enables
  stayed. RAMHT read `03000100`, the value the first run wrote, so
  nothing between the runs (no mode set) cleared PFIFO's setup.
- After the first run's PMC_ENABLE write of `FFFFFFFF`, the next run read
  `17111113`: only some bits stick, presumably the units this chip has
  (not checked against a unit list).

## What this settles

- xf86-video-nv's NV30 path is a working model for this card as it
  stands: one DMA channel, push buffer and objects in video memory, no
  context switching. Nothing crossed the PCI bus but register writes,
  PUT/GET and the CPU's own reads of the result.
- Phase 5 (the HAL engine) can be built on exactly this sequence.

## Mode sets leave the engine's state alone

After `/all`, three `V9XN34MM /dense` reads: at 1280x1024x8, after
`V9XMSW /set:1024x768x16` and after `V9XMSW /set:1280x1024x8` (both
`Result=PASS`), each through the tier-0 driver's VBE mode set. Evidence:
[`modeset/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/modeset/).

Of every register the probe reads (PMC, PBUS, PFIFO, PFB, PEXTDEV,
PGRAPH, PCRTC, PRAMDAC; PTIMER's clock left out), only three moved:

| | 1280x1024x8 | 1024x768x16 | 1280x1024x8 again |
|---|---|---|---|
| PRAMDAC VPLL, VPLL2 | `0002E10E` | `00034D04` | `0002E10E` |
| PRAMDAC_GENERAL_CONTROL | `00100100` | `00101100` | `00000100` |

Bit 12 of the general control is the 5:6:5 select at 16 bpp, as on the
RIVA 128. Bit 20 was set before the first switch and clear after the
return to 8 bpp; what sets it is not known (xf86-video-nv sets bit 20 of
PRAMDAC 608h, a different register, on some NV4x chips).

PMC_ENABLE (`17111113`), the PFIFO channel (CACHES, MODE, PUSH1,
DMA_PUSH, DMA_INSTANCE `1209h`, DMA PUT and GET both `ECh`), every PGRAPH
register read, PFB_CONFIG_0 and PCRTC_START are unchanged, and the dense
reads of RAMHT (10000h-107FFh), RAMFC, RAMRO and the objects
(12000h-123FFh) match word for word. This BIOS's VBE mode set does not
wipe instance memory, unlike the RIVA 128's
([2026-11-02](2026-11-02-riva128-2d-engine-writes.md)). The driver still
has to set the surface format and pitch for each mode, which are channel
methods, not state the mode set could keep.

## The owner's answers (chat, 2026-12-06)

- 03:03Z "Screen looks good.": the tier-0 desktop on the monitor.
- 03:04-03:05Z "Testing restart", "Restart works fine.": a normal
  Windows restart with the tier-0 driver installed completes; that was
  boot 4.
- 03:06Z: when the agent's `reboot` hung (boot 2 to 3, the restart that
  applied the WININIT renames), "the screen converted to ASCII
  characters. A page full of orange spade characters with a black
  background." So that hang was in a text mode, with the text buffer or
  font not set up, not on the graphics desktop. Whether it was Windows'
  shutdown leaving the `vbe` driver's mode, or the real-mode WININIT
  pass at the next boot, is not known.

## Not measured

- Throughput, the A8R8G8B8 surface format, overlapping blits (the
  engine's direction handling), the pattern and line objects.
- Anything on the monitor: the probe never draws to the visible screen.

## The extra boot

Boot 4 was not requested from here. The guest's activity log shows the
agent idle at 14:19:23 and starting again at 14:22:15 (guest clock),
about three minutes, before the second register probe. The owner had been
asked on GitHub 45 whether Start > Restart works; no reply yet, so how
that restart was made is not known.
