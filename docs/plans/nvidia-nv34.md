# NVIDIA GeForce FX 5200 (NV34): an NV04-style 2D engine in the nvidia family

Date: 2026-12-06

Status: Phases 0-2 done on M-28DFMK. First look
([record](../decisions/2026-12-06-m-28dfmk-nv34-fx5200-first-look.md)); the
tier-0 `nv34` row runs there since boot 3, `enable-ok` at 1280x1024x8; the
read-only register probe, and BAR1's size from Config Manager
([record](../decisions/2026-12-06-nv34-register-probe.md)); the dense
read shows the BIOS sets the PFIFO table registers but writes no tables
behind them. Phase 4 done
([record](../decisions/2026-12-06-nv34-2d-engine-writes.md)):
xf86-video-nv's bring-up runs clean on the card; fills and a blit are
exact at 8 and 16 bpp (R5G6B5) and in all 24 colour bits at 32 bpp
(X8R8G8B8 writes the top byte 0); no interrupt, no timeout. VBE mode sets
leave the channel, PGRAPH and instance memory untouched (only the pixel
clock and PRAMDAC general control move). Phase 5 done
([record](../decisions/2026-12-06-nv34-hal-engine.md)): DirectDraw fill
and copy run on the engine, V9XBLTX byte-exact at 16 and 32 bpp (32 bpp
copies in A8R8G8B8, which keeps the top byte). Phase 6 built and pulled
back ([record](../decisions/2026-12-06-nv34-no-shadow-freezes.md)): GDI on
the engine passed V9XGDI at 8 bpp, but the row without its screen shadow
froze the machine at 16 and 32 bpp, with GDI acceleration off too; with
the shadow back on both depths passed. The trigger turned out to be
write-combining: uncached, with no shadow, GDI on the engine passed too.
Phases 3 and 6 done in config B (ab444aa0,
[record](../decisions/2026-12-06-nv34-config-b-and-full-bar1.md)): no WC,
no shadow, GDI and DirectDraw fill and copy on the engine, all 128 MiB of
BAR1 mapped (DirectDraw sees 125.7 MiB); V9XGDI and V9XBLTX pass, a
23-minute soak at 8/16/32 bpp stayed up. Phase 7 done (85a75451,
[record](../decisions/2026-12-06-nv34-page-flips.md)): flips through
PCRTC 600800h, paced at 60 Hz, none declined; the monitor not seen. The
owner reports normal use fine, games included, and 32 bpp laggy on the
desktop (no GDI acceleration at 32 bpp, uncached); 5f8dc2f0 puts 32 bpp
GDI on the engine, V9XGDI passes there
([record](../decisions/2026-12-06-nv34-gdi-32bpp.md)), the lag not yet
re-checked by the owner. Next: Direct3D, its
own plan. Register facts below come from the sources named under
Sources unless a record says the card confirmed them.

Target: the GeForce FX 5200, PCI `10DE:0322` (NV34, nouveau chipset 34h),
as a third generation in the `nvidia` family (`one-family-per-vendor`). The
2D engine and command channel are NV04-style, shared by every NV4 to NV40
chip, so this tree is also where a TNT, TNT2 or GeForce2 lands later
(baselines 2026-09-11, survey 2026-11-04). Direct3D is out of scope here;
see "After this plan".

## The machine

M-28DFMK, computer W9QI7073, owner GitHub `Skelefits`
([GitHub 45](https://github.com/michaeldale/velocity9x/issues/45)). Reached
only through the remote-help relay. The owner installed Windows for this
purpose ("do whatever you want to it") but has never left the machine on
for days.

- IBM board, SiS 630 chipset, Pentium III 864 MHz, 704 MiB, Windows 98 SE.
- XFX GeForce FX 5200, subsystem `1682:203E`, revision A1, **PCI slot**
  (no AGP capability in the chain). BAR0 `D8000000` 16 MiB, BAR1
  `D0000000` **128 MiB** (Config Manager), ROM 128 KiB. VBIOS "NV34 Board -
  p162-1n", VBE 3.0. The board's SiS 6300 is disabled.
- 128 MiB video memory, measured (PFB 10020Ch). PMC_BOOT_0 `034200B1`.
- Dell 1908FP monitor (EDID).

**Restarts.** The agent's `reboot` that applied the first WININIT renames
hung on 2026-12-06 with the screen in a text mode full of orange spade
characters (owner's description). The owner then restarted Windows
normally with the tier-0 driver installed, and it worked. Whether a
driver deploy (WININIT renames) restart hangs again is not known, so a
deploy is announced on GitHub 45 first and the owner should be near the
machine; the owner was promised that. `reset` (CF9h) is an Intel
southbridge reset and is not tried on this SiS board. Probe tools run
live, without a restart, and are the cheap loop.

## Sources

- xf86-video-nv, commit `8234bcee` (2026-05-02), cloned into
  `build\external\nv34\xf86-video-nv\` (outside version control; GitLab's
  web pages refuse automated fetches, the git clone works):
  `nv_hw.c` NVLoadStateExt (engine and channel bring-up per
  architecture, `NV_ARCH_30` branch), `nv_xaa.c` (NVResetGraphics,
  NVDmaWait, NVSync, fill and blit), `nv_local.h` (NVDmaStart, PUT/GET),
  `nv_dma.h` (method offsets), `nv_driver.c` (FbUsableSize), `nv_setup.c`
  (BAR0 unit bases). NVIDIA-copyrighted, MIT-licensed. This is the model:
  2D on NV30 by direct register setup, no context switching, one channel.
- nouveau (Linux master, read 2026-12-06): `engine/fifo/regsnv04.h`,
  `engine/fifo/nv17.c`, `engine/gr/regs.h`, `subdev/instmem/nv04.c`,
  `engine/device/base.c` (chipset 34h = `nv10_fb`, `nv17_fifo`,
  `nv04_instmem`, `nv34_gr`). Second opinion on offsets.
- Linux `riva_hw.c` (`build\external\nv3\`, already collected): PCRTC
  start (600800h) and PRAMDAC offsets for NV4 and later.

## What the sources settle

| | Per the sources | Measured on M-28DFMK |
|---|---|---|
| BAR0 units | PMC 0, PFIFO 2000h, PTIMER 9000h, PFB 100000h, PGRAPH 400000h, PCRTC 600000h, PRAMDAC 680000h, PRAMIN 700000h, USER (channels) 800000h (`nv_setup.c`) | PMC, PFIFO, PFB, PCRTC, PRAMDAC, PRAMIN read sane |
| Instance memory | PRAMIN maps over the end of VRAM, 512 KiB reserved (`instmem/nv04.c`); the VBIOS image at 0-10000h | `55 AA` at PRAMIN 0 |
| RAMHT, RAMFC, RAMRO | xf86-video-nv writes PFIFO 210h = `03000100`, 214h = `00000110`, 218h = `00000112`: RAMHT at 10000h, RAMFC 11000h, RAMRO 11200h | BIOS left `00000100`, `008A0110`, `00000114`: same RAMHT and RAMFC; RAMRO 11400h |
| Objects | xf86-video-nv writes PRAMIN + 10000h: eight RAMHT entries, handles 80000010h-80000017h on channel 0 (`80011201`..`80011208`), the objects at instance 12010h-1208Ch: surfaces 2D (62h on NV10+), ROP (43h), pattern (44h), clip (19h), line (5Ch), blit (9Fh with vblank wait, else 5Fh), GDI rect (4Ah), image from CPU (77h); the push buffer's DMA object at 12090h | not read yet |
| Push buffer | 32 KiB DMA object (`00003002`, limit 7FFFh, base FbUsableSize) in video memory at FbUsableSize = top of VRAM - 128 KiB on NV30; first 8 dwords zero (the "SKIPS" race workaround), then 8 subchannel binds | — |
| Submission | method header `count << 18 \| subchannel << 13 \| method`; PUT = USER + 40h (`FIFO[0x10]`, byte offset), GET = USER + 44h | — |
| Channel setup | PFIFO: CACHE1_PUSH1 = 100h (channel 0, DMA), DMA_INSTANCE = 1209h, DMA_FETCH = `000F0078`, DMA_PUSH 1, caches on (`nv_hw.c` lines 1384-1419) | under VBE: PFIFO on, MODE 0, PUSH1 0 |
| PGRAPH init | PMC_ENABLE toggled (`FFFF00FF` then `FFFFFFFF`); DEBUG 0-4, 0x610, 0xB80/B88, 0x890 values for `NV_ARCH_30`; tile regions copied from PFB to PGRAPH 900h/6900h; PFB_CONFIG to 9A4h/9A8h and through the 750h/754h pipe port; offset/limit 820h-868h (`nv_hw.c` 1145-1382) | PGRAPH off under VBE |
| Idle | GET == PUT, then PGRAPH 700h reads 0 (`NVSync`) | — |
| 16 bpp | surface format 4 (R5G6B5) | BIOS modes are 5:6:5; no RIVA-style 5:5:5 problem expected |
| Scanout start | PCRTC 600800h, bytes (`riva_hw.c` SetStartAddress for NV4+) | reads 0 under VBE |

nouveau puts RAMFC at 18000h and RAMRO at 18800h with its own driver; this
plan follows xf86-video-nv and the BIOS (11000h, 112xxh), which already
agree.

## Phases

0. **First look.** Done 2026-12-06 (owner's V9XSURV, `vbe` diagnostics).
1. **Tier-0 row.** Done: `nv34_hw16.c`, boot 3 `enable-ok`.
2. **Register probe.** Done: `V9XN34MM`, Config Manager read, and the
   dense read of RAMHT, RAMFC, RAMRO and instance 12000h: uninitialised
   memory, nothing to preserve.
3. **Map the whole BAR1.** Raise the `nv34` row's mapping from 16 to
   128 MiB and size the heap from PFB 10020Ch, minus the top 512 KiB
   (instance memory) and xf86-video-nv's 128 KiB push area, as the GT218
   row maps its BAR1. Gate: `enable-ok`, V9XGDI, the heap size in
   V9XDDH/V9XHW. One restart.
4. **Engine write probe** (a new `V9XN34WR` tool, after the RIVA 128's
   Phase 3 probe). Live under the running desktop, no restart:
   NVLoadStateExt's engine half for `NV_ARCH_30` (not the CRTC or PLL
   half), the objects and RAMHT at the BIOS's tables, a push buffer at
   the top 128 KiB, then one solid fill and one screen-to-screen blit into
   off-screen memory past the visible 1.25 MiB, at 8, 16 and 32 bpp
   surface formats, read back by the CPU and compared pixel by pixel; the
   visible desktop is not drawn to. Record GET/PUT, PGRAPH 700h,
   PGRAPH_INTR and PFIFO_INTR before and after. Risk: a hang, which
   costs a power-cycle; the first run does setup and a single fill only.
   Built 2026-12-06: no switch runs the bring-up and one 40x5 fill at
   8 bpp; `/all` runs 8, 16 and 32 bpp with two fills and a blit each.
   PMC_INTR_EN is written 0 first, so a channel fault raises no
   interrupt. xf86-video-nv's four PTIMER writes are left out: `nv_hw.c`
   949-952 index a 32-bit pointer with byte offsets, so they land at
   9800h, 9840h, 9500h and 9400h, and 2D needs neither reading.
5. **The HAL engine.** DirectDraw fill and copy through the channel, as
   eng_nv3.c does for the RIVA 128: a mini-VDD BAR0 map service for
   chipset 34h (loader.asm accepts only NV3, A8h and 96h), the engine
   descriptor in `nv34_hw16.c`, the bring-up after every mode set, and
   idle before every CPU access. Gate: V9XDDP fill/copy checks, V9XGDI.
   One restart.
6. **GDI fill and copy** on the 16-bit side (gdi_accel.c's nvidia arm),
   screen shadow off for this row. One restart.
7. **Page flips** through PCRTC 600800h, after the probe shows the
   scanout follows a write. Probe live, driver change one restart.

## Unknowns that need a measurement

- ~~Whether a VBE mode set clears instance memory or PGRAPH state.~~ It
  does not (2026-12-06, V9XMSW to 1024x768x16 and back).
- Whether the "SKIPS" race in video-memory push buffers needs the same
  workaround on this card (taken as given).
- Whether PCI-only matters to the channel: the push buffer and every object
  live in video memory, so nothing should cross the bus but PUT/GET and
  CPU pixel access. Untested.
- What `008A0000` in the BIOS's RAMFC register means (bits 23:16); xf86
  writes 0 there.
- Clocks: NVPLL `00012502`, MPLL `00014A03` with a 13.5 or 27 MHz crystal;
  not decoded. Desk decode 2026-12-09: the straps say 27 MHz, giving a
  249.75 MHz core and 333 MHz memory
  ([the probe record](../decisions/2026-12-06-nv34-register-probe.md),
  "Clocks, decoded at the desk"). Not yet confirmed on the card.

## Decisions for Michael

1. **Software Direct3D on engine-less rows.** The tier-0 row (like the
   GT218's on 2026-11-11) dropped the software Direct3D the `vbe` package
   offered. Restore it for rows with `Direct3D = 'not-advertised'` until
   the engine exists, or accept the gap.
2. **Restart policy.** A normal Windows restart works (owner-tested). The
   one hang was the agent's `reboot` that applied WININIT renames. Either
   deploy and restart remotely with the owner told in advance, or test
   `reset` (CF9h) once with the owner at the machine.
3. **Phase 3 before Phase 4?** Phase 3 (heap) is cheap and independent; it
   can go in the same restart as Phase 5 instead, to save the owner a trip.

## After this plan

Direct3D on NV34 is its own plan,
[nvidia-nv34-3d.md](nvidia-nv34-3d.md): class 0697h (NV34_3D; 0362h,
named here before, is NV30's surf2d), whose pixel pipeline is fragment
programs only, so fixed-function texture stages need generated programs
(Mesa's nv30 driver).
