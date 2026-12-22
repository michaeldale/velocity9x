# Rage XL on a K6-2 (VOGONS report, 1.10.0): opaque textures, a Quake II crash, flicker, and slow games

Date: 2026-12-22. Status: open, not reproduced here. Source: a public
post, <https://www.vogons.org/viewtopic.php?p=1463913#p1463913>.

The machine, as posted: "cheap Chinese ATI RAGE XL", AMD K6-2 at 500 MHz,
128 MB, Windows 98 First Edition, Velocity9x 1.10.0. Not given: PCI or
AGP, the card's memory, its PCI id, the motherboard chipset. No log or
picture came with it.

## What was reported

Windows itself seemed fine. Software-rendered games were not tried.

| Game | API | Reported |
|---|---|---|
| Need for Speed III | Direct3D | Every texture is opaque: menus look odd, tyre marks are solid black. Noticeably slower than the standard driver; no numbers |
| Quake II | OpenGL | Crashes the PC before the demo starts |
| Tomb Raider | ATI 3DCIF | Works out of the box, but polygons flicker constantly. Barely 20 FPS, against close to the 30 FPS cap at 800x600 on the regular driver |
| Need for Speed II SE | Glide | Slowish. The chrome effect on the cars is missing, the horizon texture is not right, parts of the interface are missing, the in-game menu is not visible |

## What we know about each

**Need for Speed III: hypothesis, not measured.** The Mach64 Direct3D caps
do not publish `MODULATEALPHA` (`d3d_mach64.c`, the texture blend caps). A
title that finds it missing can fall back to `MODULATE`, which takes the
texel's alpha and drops the vertex's. That would make fading marks solid.
Nobody has read which op the game sets.

**Need for Speed II SE: likely, not measured on this card.** The game draws
its textured triangles with texture times Gouraud for colour and alpha
([census](../decisions/2026-10-08-nfs2se-glide-census.md)). The Mach64
refuses that when the alpha is read and a vertex is translucent, and a
refused draw is not drawn. That fits the missing menu and interface. An
[earlier reporter](2026-10-10-nfs2se-field-report-rage-xl-agp.md) also
could not see the menu. The horizon is not explained.

Both are covered by the plan
[mach64-texel-times-vertex-alpha.md](../plans/mach64-texel-times-vertex-alpha.md).

**Quake II: new, cause unknown.** Its demo runs on our Rage XL PCI in a
Pentium III. Two leads, neither proved:
- the [hard lock on the first OpenGL frame after a boot](2026-10-07-ragexl-hardlock-first-gl-frame-after-boot.md),
  seen with UT99 on our Rage XL;
- the platform: no K6 machine has a test record here. An instruction the
  K6-2 lacks is unlikely, since a scan of the HAL, ICD and Glide object
  files found none from the P6 or later.

**Tomb Raider: never run here.** An
[earlier tester's Rage Pro](2026-10-16-3dcif-games-on-a-testers-rage-pro.md)
had 30 to 65 % of its triangles refused. The keyed-draw fix that followed
was measured in Formula 1, not in this game. Whether the flicker is
refused triangles, depth or the flip is not known.

**Speed: no comparison exists.** We have never timed a Rage XL against
ATI's own driver. Two facts that may matter:
- The K6-2 has no P6 MTRRs, so the mini-VDD reports `V9X_MTRR_NO_MTRR` and
  the frame buffer is not write-combined there. Our Rage XL runs were on
  a Pentium III.
- Quake II at 640x480 on our card is limited by the chip's filling, and at
  320x240 by the driver's triangle setup
  ([record](../decisions/2026-10-08-rage-xl-draw-cost.md)). A slower CPU
  raises the second cost.

## What would settle it

From the reporter, not asked yet:
- PCI or AGP, the card's memory, and the motherboard chipset;
- `C:\V9XDIAG\V9XGL.LOG` after the Quake II crash, before running anything
  else in OpenGL;
- `V9XCIF.LOG` from a short Tomb Raider run.

Here, with a Rage XL fitted: Need for Speed III's texture ops and refusal
counts, then the plan's steps.
