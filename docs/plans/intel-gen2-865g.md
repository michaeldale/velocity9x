# Gen2 (830M to 865G): 2D on the Gen3 blitter path, then fixed-function Direct3D

Date: 2026-12-04. Status: **plan; no Gen2 machine in house, nothing run.**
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
  (offset 52h, the GMS field). 865G settings are 1, 4, 8, 16 and 32 MiB.
  There is no BSM register (that is 915 and later); the base is to be
  read from the GTT entries, as `INTELGTT.TXT` did on Ironlake.
- **Ring and blitter:** the same ring registers (`PRB0` at 2030h) and the
  same 2D commands (`XY_COLOR_BLT`, `XY_SRC_COPY_BLT`, `MI_FLUSH`) as
  Gen3. This is the part `i9xx_ring.c` and `i9xx_blt.c` should carry
  with the least change.
- **Display:** one pipe on 845G and 865G, two on 830M and 85x. The
  surface base (`DSPABASE`) is at the Gen3 offset. Ring flips through
  `MI_DISPLAY_BUFFER_INFO` are unconfirmed on Gen2; MMIO flips at vblank
  come first.
- **Cursor:** Linux marks 830, 845, 85x and 865 as needing the cursor's
  physical address, not a GTT offset. 845G and 865G use the 845-style
  cursor registers. `i9xx_cursor.c` cannot be reused unchanged.
- **3D:** a different command set from Gen3. The state packets are
  i830's, and pixels come from a fixed-function texture-blend stage per
  texture unit instead of Gen3's fragment programs. It maps directly onto
  Direct3D 6/7 texture stage states and offers no pixel shaders (no
  DDI 8). The unit count, depth formats and maximum texture size are to
  be taken from Mesa's `i830` sources, not assumed.

Sources: the Linux and Mesa files above, and xf86-video-intel's
`i830_*.c` (MIT). Whether Intel's public 845G/865G datasheets cover the
graphics registers is not checked.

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

A `V9XGEN2MM` probe in the style of the Gen4/Gen5 MMIO probes
(`build-gen4-mmio-probe.ps1`, `build-gen5-mmio-probe.ps1`). It reads, and
writes nothing:

- the host bridge's `GMCH_CTRL` and the memory top;
- the first and last GTT entries at `MMADR + 64 KiB`;
- the ring registers;
- the display plane, pipe and cursor registers.

Output goes to an INI. A decision record then sets the layout: stolen
base and size, GTT extent, ring state as the BIOS leaves it, display
plane format.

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
