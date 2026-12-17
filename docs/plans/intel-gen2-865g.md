# Gen2 (830M to 865G): 2D on the Gen3 blitter path, then fixed-function Direct3D

Date: 2026-12-04. Status: **Phase 0 runs on `vbe` (issue 41, 2026-12-17);
Phase 1's probe is built, not yet run on an 865G. No Gen2 machine in house.**
Prompted by [GitHub issue 41](https://github.com/michaeldale/velocity9x/issues/41)
(865G in an Acer Veriton 7600GT, Windows 98 SE, `V9XSURV.INI` attached).
The Toshiba 852GM/855GM field report
(`docs\probe\field-toshiba-852gm-vbe-2026-10-18\README.md`) is the only
other Gen2 evidence.

## What the parts are

Gen2 is Intel's integrated graphics from 2001 to 2004, one design across
five chipsets. The `intel-gma` family covers all of them, per the
one-family-per-vendor rule.

| Chipset | Graphics | PCI ID | Evidence here |
|---|---|---|---|
| 830M | i830 | `8086:3577` | none |
| 845G | Extreme Graphics | `8086:2562` | none |
| 852GM / 855GM | Extreme Graphics 2 | `8086:3582` | Toshiba field report (vbe, 0.19.0) |
| 865G | Extreme Graphics 2 | `8086:2572` | issue 41 survey |

Today every one of them falls through to `vbe`. That is by design: the
`intel-gma` package claims Gen3 and later only.

## What the issue 41 survey shows

| | |
|---|---|
| Graphics | `8086:2572` rev 02, subsystem `1025:0031`, 00:02.0, class `030000` |
| Host bridge | `8086:2570` (865 MCH); south bridge ICH5 `24D0` |
| BAR0 | `F0000008`: prefetchable memory, the aperture (GMADR); the VBE LFB is here |
| BAR1 | `F8100000`: registers (MMADR) |
| BAR2 | `B001`: I/O |
| VBE | 3.0, 253 x 64 KiB (16,580,608 bytes); 18 described modes to 1920x1440 at 8/16/32 bpp, 9 empty |
| EDID | DDC level 1; no block read |

The BAR order is the reverse of Gen3's (MMADR in BAR0, GMADR in BAR2, GTTADR
in BAR3). Any code that takes Gen3's layout for granted reads the aperture
as registers, so the row must carry its own layout from the first commit.

## How Gen2 differs from Gen3

Each point below is from Linux (`intel-gtt.c`, `i915`) and Mesa's classic
`i830` driver. It is to be read on a machine before code depends on it.

- **GTT:** inside the register BAR at `MMADR + 64 KiB` (Linux's
  `I810_PTE_BASE`), not a BAR of its own. It is 32 bits per entry, set up
  by the BIOS over stolen memory.
- **Stolen memory:** sized by `GMCH_CTRL` in the host bridge's config space
  (offset 52h, the GMS field). 865G settings are 1, 8 and 16 MiB; the
  datasheet reserves the codes Linux reads as 4 and 32 (3.5.15).
  There is no BSM register (that is 915 and later). Linux takes the base as
  `TOUD` (host C4h) plus TSEG's size (host 9Eh), with a FIXME; the
  datasheet's worked example puts it at `TOUD` itself. The GTT entries
  decide.
- **Ring and blitter:** the same ring registers (`PRB0` at 2030h) and the
  same 2D commands (`XY_COLOR_BLT`, `XY_SRC_COPY_BLT`, `MI_FLUSH`) as
  Gen3. This is the part `i9xx_ring.c` and `i9xx_blt.c` should carry
  with the least change.
- **Display:** one pipe on 845G and 865G, two on 830M and 85x. The
  surface base (`DSPABASE`) is at the Gen3 offset. Linux 4.4 flips Gen2
  through the ring (`intel_gen2_queue_flip`, `MI_DISPLAY_FLIP`); not run
  here, so MMIO flips at vblank come first.
- **Cursor:** Linux marks 830, 845, 85x and 865 as needing the cursor's
  physical address, not a GTT offset. 845G and 865G use the 845-style
  cursor registers. `i9xx_cursor.c` cannot be reused unchanged.
- **3D:** a different command set from Gen3. The state packets are
  i830's, and pixels come from a fixed-function texture-blend stage per
  texture unit instead of Gen3's fragment programs. It maps directly onto
  Direct3D 6/7 texture stage states and offers no pixel shaders (no
  DDI 8). Mesa's `i830` uses 4 texture units and 2048x2048 textures.

Sources: the Linux and Mesa files above, and xf86-video-intel's
`i830_*.c` and `sna/gen2_render.c` (MIT). The 865G datasheet (252514-005)
covers config space only: a 128 MiB aperture in BAR0, 512 KiB of registers
in BAR1. It does not describe the ring, blitter, display or 3D registers,
and no public Intel manual that does was found (2026-12-17).

## Hardware

There is no Gen2 machine in the fleet. Every phase after 0 needs one:

1. **The issue 41 reporter**, if they agree to remote help. That is
   remote only, and slow for a bring-up.
2. **An 865G board bought for the lab.** Common and cheap; it runs
   Windows 98 SE natively. This is the faster route, and Michael's
   decision.

The phases below assume one machine. They do not start until there is one.

## Phase 0: tier-0 on `vbe` (no code)

The reporter installs the `vbe` package from the latest release. Done
when `V9XBOOT.INI` shows `Stage=enable-ok` and the desktop runs at their
mode. Check, from the survey:

- each mode's pitch is taken from 4F01h, not computed;
- the 9 empty mode entries are skipped;
- write-combining over `F0000000` (`MtrrWrite`/`PatWrite`).

This is what most 865G owners need, and it may already work.

## Phase 1: read-only probe

`V9XG2MM.EXE` and `G2MM.VXD` (`build-gen2-mmio-probe.ps1`), in the style of
the Gen4 and Gen5 MMIO probes. It reads, and writes nothing to the chip:

- the host bridge's config space, with `GC`, `ESMRAMC` and `TOUD` decoded;
- all 32768 GTT entries at `MMADR + 64 KiB`, and what the unused ones hold;
- the fence, ring and error registers;
- pipe A, its plane and the cursor, only if they are on.

It accepts `8086:2572` only, and only with memory decoding on and the device
in D0. The line and frame counters, and everything of pipe B, are outside its
allowlist
([2026-10-15](../decisions/2026-10-15-a-disabled-pipes-counters-hang-the-945.md)).
Each stage is named on disk before it starts.

Output: `V9XG2MM.INI` and `V9XG2MM.BIN` (the table). A decision record then
sets the layout: stolen base and size, GTT extent, ring state as the BIOS
leaves it, display plane format.

Checked 2026-12-18 on the GMA 950 netbook (boot 449):

- The probe itself refuses that chip, before mapping anything.
- A rehearsal build (`-TestOn945`: the same code, the 945's BARs) ends
  `COMPLETE`. It reads entry 0 as `7F800000`, the 945's stolen base, and
  finds 8192 entries unlike the scratch page, which is the texture pool's
  size.
- The live pipe and plane reads did not run there: the panel is on pipe B.

Not run on any 865G.

`velocity9x-865g-probe-f62982a7.zip` (SHA-256 `4A5AB68E...12D9FA3`) posted on
issue 41 on 2026-12-18. The reporter is away until 2027-01-11.

## Phase 2: claim the row, 2D

- A Gen2 row in `intel-gma` (`2572` first, `3582` and `2562` named but not
  claimed until run), with its own BAR layout and stolen decode.
- Open the ring in the reserve at the top of stolen, as on Gen3.
- DirectDraw fills and copies on the blitter; then the GDI blitter
  (`gen3-gdi-blitter.md`'s path); then MMIO flips at vblank; then the
  hardware cursor through its physical address.
- Gate: every release probe that does not need 3D passes (V9XDDP's 2D
  checks, V9XCURSQ). The probe set is run from tier-0 first, so a failure
  is the row's and not the probe's.

Risk: the `intel-gma` 16-bit segments are near budget (I9XXCODE had about
39 bytes free at the last ICD change). A Gen2 row may need its own leaf
code segment rather than growing Gen3's.

## Phase 3: Direct3D on the i830 3D engine

A new engine back end beside `i9xx_3d.c`, sharing the `r3d` core as every
other engine does. It covers:

- the i830 state packets;
- the texture-blend stages from the texture stage states;
- inline vertex primitives;
- 16-bit Z first;
- textures in stolen memory, then a system-memory pool if Gen2 maps one
  as Gen3 does (to be checked).

Order, as on Gen4:

1. One flat triangle, V9XD32 T1.
2. Gouraud and depth.
3. One texture unit, then the rest.
4. Fog, alpha test and blend.
5. Flips in a full-screen app.

The gate is V9XD32 at 16 and 32 bpp. Then 3DMark 2000 and a DirectDraw
game, with scores recorded, not compared. OpenGL and Glide follow through
the shared `r3d` path once Direct3D passes, as on Gen4.

## Not in scope

- Dual-head on 830M and 85x.
- The 865G's DVO and TV-out encoders: whatever the BIOS set up is kept.
- Gen2's overlay and video decode.
- Any clock change: the BIOS's are kept.
