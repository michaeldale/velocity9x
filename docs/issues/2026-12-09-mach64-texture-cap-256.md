# Mach64 Direct3D publishes a 256-texel texture limit; ATI's driver allows 1024

Date: 2026-12-09. Status: open (desk finding; the larger sizes are not
measured on any Mach64).

Source: VOGONS thread "ATi RagePro drivers and software"
(<https://www.vogons.org/viewtopic.php?t=106052>), posts
[p1427268](https://www.vogons.org/viewtopic.php?p=1427268#p1427268) and
[p1439040](https://www.vogons.org/viewtopic.php?p=1439040#p1439040),
which report ATI's Rage Pro limits as 8 texels minimum and 1024 maximum.

## What the tree does

Verified in code: `src/display32/d3d/d3d_mach64.c:56-68` sets
`texture_size_min` 2 and `texture_size_max` 256, "as the policy accepts".
That is the limit for the whole Mach64 class, Rage II and Rage Pro alike.

## Why it matters

A title that asks for 512 or 1024 textures, or reads the caps and picks its
largest set, gets smaller textures or refuses the device on our driver where
ATI's driver would accept it. Same shape as the OpenGL ICD's 512 cap fixed
on 2026-12-09 ([record](2026-12-09-gl-icd-512-texture-cap-vlc.md)).

## What would close it

1. Find what limits 256 in the policy: the texture size register field,
   the offset alignment (`V9X_M64_TEXTURE_BASE_ALIGN`) or memory. Cite the
   register reference.
2. If the hardware takes larger edges, raise the cap per chip class, with a
   heap check so a 1024x1024x16 texture (2 MiB) is refused cleanly on a
   4 MiB board.
3. Measure on the Rage XL and Rage IIC with a probe that draws a 512 and a
   1024 texture and reads the result back.

The minimum of 8 that ATI reports is the other direction; ours is looser
(2) and needs no change unless a title depends on it.
